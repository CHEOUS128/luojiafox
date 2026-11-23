"""Film four independent 2027 RMUL cameras on the official 3v3 venue. See README for sources."""
import argparse
import hashlib
import json
import math
from pathlib import Path
import struct
import tempfile

import numpy as np

from prepare_full_match import encoded_pair, render_master
from prepare_match_scene import atomic_write, package, verify
from render_match import make_props, mesh_arrays, surface_lookup, SEATS


# hxyulin/rm-map-tools release rm2027-assets-20261015, rmul2027-3v3/full-map.glb.
# The input CAD is DJI/RoboMaster's RMUL2027_3V3_V1.0.0.stp. Do not package the CAD.
VENUE_SHA256 = "0f53f10a132730dcf11c9255d6696981fc40b3b637e7f48d8cbfcd17ec122f2d"
CAMERAS = (1, 3, 101, 103)
FPS = 20
SECONDS = 301
FROZEN_SECONDS = (0, 120, 300)


def import_venue(source, target):
    data = source.read_bytes()
    if hashlib.sha256(data).hexdigest() != VENUE_SHA256:
        raise ValueError("Expected rmul2027-3v3/full-map.glb from the pinned release")
    length = struct.unpack_from("<I", data, 12)[0]
    gltf = json.loads(data[20:20+length])
    payload = memoryview(data)[28+length:]

    def attr(index):
        item = gltf["accessors"][index]
        view = gltf["bufferViews"][item["bufferView"]]
        dtype = {5123: "<u2", 5125: "<u4", 5126: "<f4"}[item["componentType"]]
        arity = {"SCALAR": 1, "VEC3": 3}[item["type"]]
        offset = view.get("byteOffset", 0) + item.get("byteOffset", 0)
        return np.frombuffer(payload, dtype, item["count"]*arity, offset).reshape(-1, arity)

    vertices, triangles, count = [], [], 0
    record = np.dtype([("position", "<i2", (4,)), ("color", "u1", (4,)), ("uv", "<f2", (2,))])
    # Source mesh uses negative Y up. Red supply is at (+4.76, -2.99) in source XZ.
    # In the rulebook top view red is at upper left: (-4.76, -2.99).
    axes = np.array([-1., -1., 1.])
    for group in gltf["meshes"][0]["primitives"]:
        positions = attr(group["attributes"]["POSITION"]) * axes
        normals = attr(group["attributes"]["NORMAL"]) * axes
        material = gltf["materials"][group["material"]]["extras"]["step_colour_srgb"]
        shade = .68 + .32 * np.maximum(0, normals @ np.array([-.28, .92, -.27]))
        block = np.zeros(len(positions), dtype=record)
        block["position"][:, :3] = np.rint(positions * 1024)
        block["color"][:, :3] = np.rint(np.clip(np.array(material) * shade[:, None], 0, 1)*255)
        vertices.append(block.tobytes())
        local = attr(group["indices"]).ravel().astype("<u4")
        triangles.append((count + local).tobytes())
        count += len(positions)
    indices = b"".join(triangles)
    header = struct.pack("<8sIIII", b"RMUF27V1", count, len(indices)//4, 1, 1)
    atomic_write(target, header+b"".join(vertices)+indices+b"\xff"*4)


# Coordinates are (seconds of match time, x right in metres, z down in metres).
# x=z=0 is the centre cross in rulebook Figure 3-1. All cameras share these tracks.
# The centre control square is 3 m wide (Figure 3-10).
TRACKS = {
    1: [(0,-4.76,-3.10),(5,-4.76,-3.10),(21,-4.78,-1.27),(42,-4.79,.28),
        (63,-4.75,-.55),(81,-4.81,-2.61),(101,-4.77,-2.9),(116,-4.76,-1.24),
        (122,-4.76,-1.24),(150,-4.78,.64),(176,-4.8,.27),(193,-4.78,-1.4),
        (218,-4.72,-2.85),(245,-4.79,-1.56),(269,-4.79,.55),(299,-4.79,-1.4)],
    3: [(0,-4.02,-2.70),(2,-4.02,-2.70),(11,-4.04,1.57),(17,-2.43,1.83),
        (23,-.58,1.86),(25,-.40,1.50),(27,-.18,1.05),(30,-.09,.53),(34,.02,.10),(48,.04,-.09),
        (53,-.12,1.02),(55,-.19,1.50),(60,-.32,1.78),(65,-.43,1.82),(78,-2.13,2.04),(93,-3.83,2.26),
        (116,-3.91,1.84),(122,-3.91,1.84),(144,-1.79,2.34),(159,-.77,2.04),
        (177,-.3,2.12),(190,-.65,2.74),(219,-2.97,2.16),(241,-3.89,2.13),
        (267,-3.96,.35),(285,-4.00,-2.68),(299,-3.99,-1.44)],
    7: [(0,-5.51,-2.08),(4,-5.51,-2.08),(26,-5.60,.19),(52,-5.44,2.17),
        (76,-3.80,3.06),(98,-2.12,3.05),(116,-2.71,3.15),(122,-2.71,3.15),
        (150,-4.61,3.08),(179,-5.43,2.07),(210,-5.52,-.41),(238,-5.55,-2.22),
        (267,-5.53,-.49),(299,-5.50,1.88)]
}
# Blue has its own approach and delayed centre occupancy (90..126s).
BLUE_INFANTRY = [(0,4.00,2.65),(5,4.00,2.65),(27,3.99,.12),(46,3.96,-1.82),
    (58,2.63,-1.96),(69,2.01,-1.93),(80,.75,-1.81),(85,.47,-1.50),(87,.40,-1.08),(90,.21,-.53),
    (96,.02,-.10),(116,-.04,-.99),(120,-.14,-1.50),(121,-.14,-1.50),(126,.21,-1.78),(131,.45,-1.81),
    (152,2.33,-2.04),(171,3.75,-1.95),(179,3.95,-.93),(186,3.95,-.93),
    (205,4.03,1.38),(219,4.00,2.63),(246,3.97,1.24),(269,3.98,-1.78),(299,1.88,-2.03)]


def track_points(seat):
    if seat == 103:
        return BLUE_INFANTRY
    if seat < 100:
        return TRACKS[seat]
    return [(t, -x, -z) for t,x,z in TRACKS[seat-100]]


def interpolate_track(knots, times):
    # Smooth stops without overshooting or rounding a corner through a wall.
    t, x, z = np.asarray(knots).T
    index = np.clip(np.searchsorted(t,times,side="right")-1,0,len(t)-2)
    fraction = np.clip((times-t[index])/(t[index+1]-t[index]),0,1)
    blend = fraction*fraction*(3-2*fraction)
    return (x[index]+(x[index+1]-x[index])*blend, z[index]+(z[index+1]-z[index])*blend)


def actor_frames(mesh):
    times = np.arange(SECONDS*FPS)/FPS
    ground = surface_lookup(mesh_arrays(mesh))
    actors = np.zeros((len(times),len(SEATS),4))
    for index, seat in enumerate(SEATS):
        if seat % 100 == 4:
            actors[:,index,:3] = [100,-100,100]  # unused UC slots, outside scene and shadows
            continue
        x,z = interpolate_track(track_points(seat),times)
        y = np.array([ground(xx,zz) for xx,zz in zip(x,z)])
        if np.max(np.abs(np.diff(y))) > .04:
            raise ValueError(f"Seat {seat} has a vertical step above 4 cm on its route")
        dx,dz = np.gradient(x), np.gradient(z)
        heading = 0 if seat < 100 else math.pi
        for frame in range(len(times)):
            if dx[frame]**2+dz[frame]**2 > 1e-9:
                angle = math.atan2(dz[frame],dx[frame])
                heading += np.clip(math.atan2(math.sin(angle-heading),math.cos(angle-heading)),-.07,.07)
            actors[frame,index,3] = heading
        actors[:,index,:3] = np.column_stack([x,y,z])
    return actors


def camera_poses(actors, seat, folder):
    index = SEATS.index(seat)
    frames = len(actors)
    eyes = actors[:,index,:3].copy()
    eyes[:,1] += .64 if seat % 100 == 1 else .56
    t = np.arange(frames)/FPS
    # Broad, smoothly moving camera composition, independent of vehicle travel direction.
    # Central cameras look across the far half; outer cameras see toward the midfield.
    sign = 1 if seat < 100 else -1
    look_x = sign * (2.7 + .30*np.sin(t*.088))
    look_z = sign * (1.00*np.sin(t*.095+.8)+.45*np.sin(t*.16))
    yaw = np.arctan2(look_z-eyes[:,2], look_x-eyes[:,0])
    pitch = -.15+.035*np.sin(t*.1)
    poses = np.column_stack([eyes,yaw,pitch,actors.reshape(frames,-1)])
    # The playback clock can repeat these whole seconds on the ready/pause/end screen.
    for second in FROZEN_SECONDS:
        start = second*FPS
        poses[start:start+FPS] = poses[start]
    if seat == 103:
        poses[180*FPS:185*FPS,:5] = poses[180*FPS,:5]
    poses.astype("<f4").tofile(folder/"poses.bin")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for key in ("glb", "renderer", "ffmpeg", "output", "work"):
        parser.add_argument("--"+key, type=lambda s: Path(s).resolve(), required=True)
    parser.add_argument("--seats", type=int, nargs="+", choices=CAMERAS, default=CAMERAS)
    args = parser.parse_args()
    args.work.mkdir(parents=True,exist_ok=True)
    args.output.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=args.work) as scratch:
        args.mesh = Path(scratch)/"league.mesh"
        import_venue(args.glb,args.mesh)
        generate_cameras(args)


def generate_cameras(args):
    actors = actor_frames(args.mesh)
    # Include all poses and the venue identity to prevent mixing old and new camera tracks.
    scene_id = hashlib.sha256(actors.astype("<f4").tobytes()+Path(__file__).read_bytes()).hexdigest()
    for seat in args.seats:
        folder = args.work/str(seat)
        folder.mkdir(exist_ok=True)
        make_props(folder)
        camera_poses(actors,seat,folder)
        master = folder/"master.mp4"
        print(f"Rendering 3v3 seat {seat}",flush=True)
        render_master(args,folder,seat,master)
        large,small = encoded_pair(args.ffmpeg,master,SECONDS,FROZEN_SECONDS)
        data = package(large,small,seconds=SECONDS)
        report = verify(args.ffmpeg,data,seconds=SECONDS,frozen_seconds=FROZEN_SECONDS)
        report.update(seat=seat,source_glb_sha256=VENUE_SHA256,scene_id=scene_id)
        atomic_write(args.output/f"{seat}.rbn",data)
        atomic_write(folder/"verified.json",json.dumps(report,indent=2).encode("ascii"))
        print(f"Verified {seat}: {report['file_bytes']} B",flush=True)
    reports = [args.work/str(seat)/"verified.json" for seat in CAMERAS]
    if all(path.is_file() for path in reports):
        records = [json.loads(path.read_bytes()) for path in reports]
        rows = []
        for seat, rec in zip(CAMERAS,records):
            if (rec["seat"] != seat or rec["scene_id"] != scene_id or
                rec["sha256"] != hashlib.sha256((args.output/f"{seat}.rbn").read_bytes()).hexdigest()):
                raise ValueError("The four captures do not belong to this revision")
            rows.append(f"{seat} {rec['payload_crc32']}\n")
        atomic_write(args.output/"manifest.txt","".join(rows).encode("ascii"))


if __name__ == "__main__":
    main()
