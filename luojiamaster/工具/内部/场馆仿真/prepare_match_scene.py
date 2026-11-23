"""Shared recording writer and decoder verification for the local venues."""
from collections import defaultdict
import hashlib
from pathlib import Path
import re
import struct
import subprocess
import tempfile
import zlib


FPS = 20
PERIOD_US = 1_000_000 // FPS
OUTER = struct.Struct("<8sIIII")
RECORD = struct.Struct("<4sII")
BODY = struct.Struct("<QBBHHI")
RBN_HEADER = struct.pack("<8sII", b"RBNCAP1\n", 2, 0)
START_CODE = re.compile(b"\x00\x00(?:\x00)?\x01")


def ffmpeg(exe, args, data=None):
    return subprocess.run([str(exe), "-nostdin", "-hide_banner", "-loglevel", "error", *args],
                          input=data, stdout=subprocess.PIPE, check=True, timeout=360).stdout


def crc_rows(text):
    return [row.split(",") for row in text.decode("ascii").splitlines() if row and not row.startswith("#")]


def access_units(exe, stream, codec, seconds):
    crc = ffmpeg(exe, ["-f", codec, "-i", "pipe:0", "-map", "0:v", "-c", "copy",
                       "-f", "framecrc", "pipe:1"], stream)
    frames, pos = [], 0
    for row in crc_rows(crc):
        size = int(row[4])
        frame = stream[pos:pos+size]
        if not frame or len(frame) != size or zlib.adler32(frame, 0) != int(row[5], 16):
            raise ValueError(f"{codec}: access-unit checksum mismatch")
        if len(frames) % FPS == 0:
            nals = [frame[m.end()] for m in START_CODE.finditer(frame) if m.end() < size]
            if codec == "hevc":
                types = [(n >> 1) & 63 for n in nals]
                valid = types and types[0] == 32 and {32, 33, 34}.issubset(types) and bool({19, 20} & set(types))
            else:
                types = [n & 31 for n in nals]
                valid = {5, 7, 8}.issubset(types)
            if not valid:
                raise ValueError(f"{codec}: missing independent keyframe at {len(frames) / FPS:g}s: {types}")
        frames.append(frame)
        pos += size
    if pos != len(stream) or len(frames) != FPS * seconds:
        raise ValueError(f"{codec}: got {len(frames)} frames for {seconds}s")
    return frames


def rec(t, lane, payload):
    label, transport = ((b"video-stream", 2), (b"CustomByteBlock", 1))[lane]
    body = BODY.pack(t, transport, 1, len(label), 0, len(payload)) + label + payload
    return RECORD.pack(b"REC2", len(body), zlib.crc32(body)) + body


def package(wide, narrow, seconds):
    inner, seq = bytearray(RBN_HEADER), 0
    for i, (large, small) in enumerate(zip(wide,narrow,strict=True)):
        at = i * PERIOD_US
        for j, offset in enumerate(range(0,len(large),1400)):
            chunk = large[offset:offset+1400]
            inner.extend(rec(at, 0, struct.pack(">HHI", i, j, len(large)) + chunk))
        for j, offset in enumerate(range(0,len(small),296)):
            chunk = small[offset:offset+296]
            wire = struct.pack(">HH",len(chunk)+2,seq) + chunk
            inner.extend(rec(at+j*20_000, 1, b"\x0a\xac\x02"+wire.ljust(300,b"\0")))
            seq = (seq+1) & 65535
    return OUTER.pack(b"LJSCENE1",seconds,FPS,len(inner),zlib.crc32(inner)) + inner


def verify(exe, data, seconds, frozen_seconds=()):
    magic, length, fps, n, crc = OUTER.unpack_from(data)
    stream = memoryview(data)[OUTER.size:]
    if (magic,length,fps,n,crc) != (b"LJSCENE1",seconds,FPS,len(stream),zlib.crc32(stream)) or stream[:16] != RBN_HEADER:
        raise ValueError("Invalid scene header")
    wide, small = defaultdict(bytearray), defaultdict(bytearray)
    packets = [0,0]
    latest_packet, largest_size, seq = -20_000, 0, 0
    previous_t, pos = -1, 16
    while pos < len(stream):
        tag, size, checksum = RECORD.unpack_from(stream,pos)
        record = stream[pos+RECORD.size:pos+RECORD.size+size]
        pos += RECORD.size + size
        if tag != b"REC2" or len(record) != size or zlib.crc32(record) != checksum:
            raise ValueError("Invalid record length or checksum")
        t, transport, direction, channel, peer, wire_size = BODY.unpack_from(record)
        name = bytes(record[BODY.size:BODY.size+channel])
        wire = record[BODY.size+channel+peer:]
        if direction!=1 or wire_size!=len(wire) or not previous_t<=t<FPS*seconds*PERIOD_US:
            raise ValueError("Invalid receive record time/size")
        previous_t=t
        index=t//PERIOD_US
        if transport==2 and name==b"video-stream":
            fr,j,total = struct.unpack_from(">HHI",wire)
            if t%PERIOD_US or fr!=index or len(wide[fr])!=1400*j or len(wire[8:])!=min(1400,total-1400*j):
                raise ValueError("Invalid UDP shards")
            wide[fr].extend(wire[8:])
            packets[0]+=1
        elif transport==1 and name==b"CustomByteBlock":
            if len(wire)!=303 or wire[:3]!=b"\x0a\xac\x02" or t-latest_packet<20_000:
                raise ValueError("Invalid narrow packet pacing or protobuf")
            length, wire_seq = struct.unpack_from(">HH",wire,3)
            if wire_seq!=seq%65536 or not 2<length<=298 or any(wire[5+length:]):
                raise ValueError("Invalid narrow sequence, length, or padding")
            small[index].extend(wire[7:5+length])
            if len(small[index])>592 or t%PERIOD_US not in (0,20_000):
                raise ValueError("Narrow AU exceeds budget")
            seq+=1
            latest_packet=t
            largest_size=max(largest_size,len(small[index]))
            packets[1]+=1
        else:
            raise ValueError("Unexpected transport")
    stats={}
    for lane, packets_by_frame, codec in ((0,wide,"hevc"),(1,small,"h264")):
        if sorted(packets_by_frame)!=list(range(FPS*seconds)):
            raise ValueError(f"Missing {codec} frames")
        elementary=b"".join(packets_by_frame[i] for i in range(FPS*seconds))
        hashes=ffmpeg(exe,["-f",codec,"-i","pipe:0","-map","0:v","-fps_mode","passthrough",
                           "-c:v","rawvideo","-f","framehash","-hash","sha256","pipe:1"],elementary)
        rows=crc_rows(hashes)
        if len(rows)!=FPS*seconds: raise ValueError(f"{codec}: decoder returned {len(rows)} frames")
        stats[codec]=dict(frames=len(rows), packets=packets[lane], bytes=len(elementary),
                          first=rows[0][5].strip(),last=rows[-1][5].strip())
        if frozen_seconds:
            unique = [len({r[5] for r in rows[t*FPS:(t+1)*FPS]}) for t in frozen_seconds]
            if any(n != 1 for n in unique):
                raise ValueError(f"{codec}: holding frame changed during {frozen_seconds}: {unique}")
            stats[codec]["hold_unique_frames"] = unique
    return dict(seconds=seconds, fps=FPS, narrow_max_au_B=largest_size, lanes=stats,
                file_bytes=len(data), file_crc32=f"{zlib.crc32(data):08x}",
                payload_crc32=f"{crc:08x}", sha256=hashlib.sha256(data).hexdigest())


def atomic_write(path, contents):
    with tempfile.NamedTemporaryFile(dir=path.parent, delete=False) as tmp:
        name = Path(tmp.name)
        try:
            tmp.write(contents)
        except BaseException:
            tmp.close()
            name.unlink(missing_ok=True)
            raise
    try:
        name.replace(path)
    finally:
        name.unlink(missing_ok=True)
