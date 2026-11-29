"""Check the Windows folder and both Ubuntu offline bundles on the release host."""
import hashlib
import os
import subprocess
import sys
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
    require(not (win / "测试素材/场馆仿真").exists(), "obsolete Windows scene recordings")
    print("Windows executable OK")

    packages = repo / "luojiamaster_linux/packages"
    published = {path.relative_to(packages).as_posix() for path in packages.rglob("*.deb")}
    expected_packages = {f"{arch}/luojiamaster_{version}_{arch}.deb" for arch in ("amd64", "arm64")}
    require(published == expected_packages, "missing or unexpected Ubuntu packages: " +
            ", ".join(sorted(published ^ expected_packages)))
    for arch in ("amd64", "arm64"):
        expected = {f"{arch}/luojiamaster_{version}_{arch}.deb"}
        seen = set()
        for line in (packages / arch / "SHA256SUMS").read_text(encoding="ascii").splitlines():
            digest, name = line.split()
            require(name in expected and name not in seen, f"{arch}: unexpected package {name}")
            seen.add(name)
            data = (packages / name).read_bytes()
            require(data.startswith(b"!<arch>\n") and len(data) < 100 * 1024**2, name)
            require(hashlib.sha256(data).hexdigest() == digest, f"{name}: SHA256")
        require(seen == expected, f"{arch}: incomplete bundle")
        print(f"Ubuntu {arch} {version}: offline package OK")


if __name__ == "__main__":
    try:
        verify()
    except (OSError, ValueError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
