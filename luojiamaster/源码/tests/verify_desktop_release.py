"""Check the Windows folder and both Ubuntu offline bundles on the release host."""
import hashlib
import os
import struct
import subprocess
import sys
import zlib
from pathlib import Path


def require(condition, reason):
    if not condition:
        raise ValueError(reason)


def verify():
    repo = Path(__file__).resolve().parents[3]
    version = (repo / "luojiamaster/源码/VERSION").read_text().strip()
    win = repo / "luojiamaster_windows"
    exe = win / "luojiamaster.exe"
    with exe.open("rb") as stream:
        require(stream.read(2) == b"MZ", "missing Windows executable")
    if os.name == "nt":
        for arg, expected in [("--version", version), ("--edition", "luojiamaster viewer")]:
            require(subprocess.check_output([str(exe), arg], timeout=10).decode().strip() == expected, arg)
    for event, seats in [("2027高校联盟赛", {1, 3, 101, 103}), ("2027超级对抗赛", {1, 3, 4, 101, 103, 104})]:
        folder = win / "测试素材/场馆仿真" / event / "完整赛程"
        seen = set()
        for line in (folder / "manifest.txt").read_text(encoding="ascii").splitlines():
            seat, crc = line.split()
            require(int(seat) not in seen, "duplicate seat")
            seen.add(int(seat))
            data = (folder / f"{seat}.rbn").read_bytes()
            header = struct.unpack_from("<8sIIII", data)
            body = memoryview(data)[24:]
            seconds = 301 if len(seats) == 4 else 421
            require(header == (b"LJSCENE1", seconds, 20, len(body), int(crc, 16))
                    and zlib.crc32(body) == int(crc, 16), f"{event} {seat}: replay CRC")
        require(seen == seats, f"{event}: incomplete seats")
    print("Windows executable and 10 replay CRCs OK")

    packages = repo / "luojiamaster_linux/packages"
    for arch in ("amd64", "arm64"):
        expected = {f"{arch}/luojiamaster_{version}_{arch}.deb",
                    f"common/luojiamaster-replay-league_{version}_all.deb",
                    f"common/luojiamaster-replay-cup_{version}_all.deb"}
        seen = set()
        for line in (packages / arch / "SHA256SUMS").read_text(encoding="ascii").splitlines():
            digest, name = line.split()
            require(name in expected and name not in seen, f"{arch}: unexpected package {name}")
            seen.add(name)
            data = (packages / name).read_bytes()
            require(data.startswith(b"!<arch>\n") and len(data) < 100 * 1024**2, name)
            require(hashlib.sha256(data).hexdigest() == digest, f"{name}: SHA256")
        require(seen == expected, f"{arch}: incomplete bundle")
        print(f"Ubuntu {arch} {version}: three offline packages OK")


if __name__ == "__main__":
    try:
        verify()
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
