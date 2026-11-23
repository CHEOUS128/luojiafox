"""Build the six independent offline UC27 match cameras from the client's exported track CSV.
Compile render_scene.cpp and export_full_tracks.cpp first. Inputs stay on the authoring PC.
Each seat has a full, independently seekable 421-second wide and narrow RBN recording.
"""
import argparse
import hashlib
import json
import math
from pathlib import Path
import subprocess

import numpy as np

from prepare_match_scene import access_units, atomic_write, ffmpeg, package, verify
from render_match import SEATS, make_props, mesh_arrays, surface_lookup

FPS, SECONDS = 20, 421
FRAMES = FPS * SECONDS
CAMERAS = (1, 3, 4, 101, 103, 104)


def all_poses(path, mesh):
    rows = np.loadtxt(path, delimiter=",", skiprows=1).reshape(FRAMES, len(SEATS), 4)
    if not np.all(rows[:, :, 0] == np.arange(FRAMES)[:, None]) or not np.all(rows[:, :, 1] == SEATS):
        raise ValueError("Track export needs 8420 ordered rows per seat")
    x, z = rows[:, :, 2], rows[:, :, 3]
    if not np.all(np.isfinite(rows)) or np.max(np.abs(x)) > 14 or np.max(np.abs(z)) > 7.5:
        raise ValueError("Invalid field coordinates")
    ground = surface_lookup(mesh_arrays(mesh))
    y = np.array([[ground(a, b) for a, b in zip(xx, zz)] for xx, zz in zip(x, z)])
    # Keep the last known chassis heading across a hold, and use a short window at a corner.
    frames = np.arange(FRAMES)
    ahead, behind = np.minimum(FRAMES-1, frames+4), np.maximum(0, frames-4)
    dx, dz = x[ahead] - x[behind], z[ahead] - z[behind]
    heading = np.arctan2(dz, dx)
    for j, seat in enumerate(SEATS):
        current = 0. if seat < 100 else math.pi
        for i in range(FRAMES):
            if dx[i,j]**2 + dz[i,j]**2 > 1e-6:
                target = heading[i,j]
                delta = math.atan2(math.sin(target-current), math.cos(target-current))
                current += np.clip(delta, -.075, .075)
            heading[i,j] = current
    return np.stack([x, y, z, heading], axis=2)


def write_camera_poses(actors, seat, directory):
    idx = SEATS.index(seat)
    eyes = actors[:,idx,:3].copy()
    eyes[:,1] += .64 if seat % 100 == 1 else .56
    yaw = actors[:,idx,3].copy()
    # For the shared ramp check the red-3 observer looks at the physical red-4 cart.
    if seat == 3:
        four = actors[:,SEATS.index(4)]
        target = np.arctan2(four[:,2]-eyes[:,2], four[:,0]-eyes[:,0])
        time = np.arange(FRAMES)/FPS
        blend = np.clip(np.minimum((time-3)/4, (22-time)/4), 0, 1)
        blend = blend*blend*(3-2*blend)
        yaw += blend*np.arctan2(np.sin(target-yaw), np.cos(target-yaw))
    pitch = np.full(FRAMES,-.116)
    poses = np.column_stack((eyes, yaw, pitch, actors.reshape(FRAMES,-1)))
    for second in (0, 120, 420):
        start = second * FPS
        poses[start:start+FPS] = poses[start]
    poses.astype("<f4").tofile(directory/"poses.bin")


def render_master(args, folder, seat, master):
    command = [str(args.renderer), str(args.mesh), str(folder), "--camera", str(SEATS.index(seat))]
    encode = [str(args.ffmpeg), "-y","-nostdin","-loglevel","error","-f","rawvideo","-pixel_format","rgba",
              "-video_size","640x360","-framerate",str(FPS),"-i","pipe:0","-an","-pix_fmt","yuv420p",
              "-c:v","libx264","-threads","3","-preset","ultrafast","-crf","15",str(master)]
    with subprocess.Popen(command,stdout=subprocess.PIPE) as renderer:
        try:
            subprocess.run(encode,stdin=renderer.stdout,check=True)
        finally:
            renderer.stdout.close()
        if renderer.wait():
            raise RuntimeError("Venue renderer failed")


def freeze_holds(wide, narrow, held):
    # During a frozen match second, every access unit is the independently
    # decodable still from its start. Sustains both packet clocks without
    # motion or prediction drift, even when resumed from a holding screen.
    for stream in (wide,narrow):
        for second in held:
            first = second * FPS
            stream[first:first+FPS] = [stream[first]] * FPS


def encoded_pair(exe, source, seconds=SECONDS, held=(0, 120, 420)):
    base = ["-threads","2","-i",str(source),"-map","0:v:0","-an","-fps_mode","passthrough"]
    wide = ffmpeg(exe, [*base, "-c:v","libx265","-preset","ultrafast","-crf","29",
        "-x265-params","keyint=20:min-keyint=20:scenecut=0:bframes=0:open-gop=0:repeat-headers=1:aud=0:pools=3:frame-threads=2:log-level=error",
        "-bsf:v","filter_units=remove_types=35|39|40","-f","hevc","pipe:1"])
    large = access_units(exe,wide,"hevc",seconds)
    gops = [None]*seconds
    # Every one-second group has independent headers and exactly one IDR.
    # Preserve the whole group from a single encode so P frames have the same reference.
    for qp in (37, 43, 47, 50, 51):
        data = ffmpeg(exe, [*base,"-vf","crop=480:270,scale=192:108,setsar=1",
            "-c:v","libx264","-threads","2","-preset","veryfast","-tune","zerolatency","-qp",str(qp),
            "-x264-params","keyint=20:min-keyint=20:scenecut=0:bframes=0:repeat-headers=1:aud=1:ipratio=0.70",
            "-bsf:v","filter_units=remove_types=6","-f","h264","pipe:1"])
        units = access_units(exe,data,"h264",seconds)
        for i in range(seconds):
            group = units[i*FPS:(i+1)*FPS]
            if gops[i] is None and max(map(len,group)) <= 592:
                gops[i] = group
        if all(group is not None for group in gops):
            narrow = [frame for gop in gops for frame in gop]
            freeze_holds(large,narrow,held)
            return large,narrow
    raise ValueError("Narrow video cannot meet two-packet limit")


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    for name in ("mesh","renderer","ffmpeg","tracks","work","output"):
        ap.add_argument("--"+name,required=True,type=lambda s:Path(s).resolve())
    ap.add_argument("--seats",type=int,nargs="+",choices=CAMERAS,default=CAMERAS)
    args=ap.parse_args()
    args.work.mkdir(parents=True,exist_ok=True)
    args.output.mkdir(parents=True,exist_ok=True)
    actors = all_poses(args.tracks,args.mesh)
    for seat in args.seats:
        folder = args.work/str(seat)
        folder.mkdir(exist_ok=True)
        make_props(folder)
        write_camera_poses(actors,seat,folder)
        master = folder/"master.mp4"
        print(f"Rendering seat {seat}",flush=True)
        render_master(args,folder,seat,master)
        print(f"Encoding seat {seat}",flush=True)
        data=package(*encoded_pair(args.ffmpeg,master),seconds=SECONDS)
        stats=verify(args.ffmpeg,data,seconds=SECONDS,frozen_seconds=(0,120,420))
        stats["tracks_sha256"]=hashlib.sha256(args.tracks.read_bytes()).hexdigest()
        stats["seat"]=seat
        atomic_write(args.output/f"{seat}.rbn",data)
        (folder/"verified.json").write_text(json.dumps(stats,indent=2),encoding="utf8")
        print(f"Verified seat {seat}: {stats['file_bytes']} B", flush=True)
    reports=[args.work/str(seat)/"verified.json" for seat in CAMERAS]
    if all(path.is_file() for path in reports):
        records=[json.loads(path.read_bytes()) for path in reports]
        expected=hashlib.sha256(args.tracks.read_bytes()).hexdigest()
        if not all(report["tracks_sha256"]==expected and
                   hashlib.sha256((args.output/f"{seat}.rbn").read_bytes()).hexdigest()==report["sha256"]
                   for seat,report in zip(CAMERAS,records)):
            raise ValueError("Six captures must come from the same track export")
        atomic_write(args.output/"manifest.txt","".join(f"{seat} {rec['payload_crc32']}\n"
            for seat,rec in zip(CAMERAS,records)).encode("ascii"))


if __name__=="__main__":
    main()
