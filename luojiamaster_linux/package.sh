#!/usr/bin/env bash
# Called by build.sh after the native build and all registered tests.
set -euo pipefail
# All builders must produce identical architecture-independent replay packages.
export SOURCE_DATE_EPOCH=1704067200
export TZ=UTC LC_ALL=C
here=$(cd -- "$(dirname -- "$0")" && pwd -P)
repo=$(dirname -- "$here")
src="$repo/luojiamaster/源码"
deps="$src/3rdparty_downloads"
build=$1
arch=$2
version=$3
[[ $(dpkg --print-architecture) == "$arch" ]]
dpkg --validate-version "$version"
tmp=$(mktemp -d "$build/package.XXXXXXXX")
trap 'rm -rf -- "$tmp"' EXIT
umask 022
payload="$tmp/client"
target="$payload/opt/luojiamaster"
mkdir -p "$target/lib" "$payload/usr/share/applications" "$target/arena"
install -m 755 "$build/client/luojiamaster" "$target/luojiamaster"
strip --strip-unneeded "$target/luojiamaster"
patchelf --set-rpath '$ORIGIN/lib' "$target/luojiamaster"
for name in avcodec swscale avutil; do
    lib=$(readlink -f "$build/ffmpeg-prefix/lib/lib$name.so")
    soname=$(patchelf --print-soname "$lib")
    install -m 644 "$lib" "$target/lib/$soname"
    patchelf --set-rpath '$ORIGIN' "$target/lib/$soname"
done
install -m 644 "$repo/luojiamaster_windows/arena/NOTICE.md" "$target/arena/"
install -m 644 "$here/luojiamaster.desktop" "$payload/usr/share/applications/"
python3 - "$src/resources/app_icon.ico" "$payload" <<'PY'
from PIL import Image
from pathlib import Path
import sys
icons = Image.open(sys.argv[1]).ico
size = max(icons.sizes())
dst = Path(sys.argv[2]) / f"usr/share/icons/hicolor/{size[0]}x{size[1]}/apps/luojiamaster.png"
dst.parent.mkdir(parents=True, exist_ok=True)
icons.getimage(size).save(dst)
PY

licenses="$payload/usr/share/doc/luojiamaster/licenses"
mkdir -p "$licenses"
install -m 644 "$src/LICENSE" "$licenses/luojiamaster"
for item in abseil-cpp/LICENSE async_mqtt/LICENSE imgui/LICENSE.txt protobuf/LICENSE readerwriterqueue/LICENSE.md spdlog/LICENSE stb/LICENSE; do
    install -m 644 "$deps/$item" "$licenses/${item%%/*}"
done
install -m 644 "$build/sources/glfw-3.4/LICENSE.md" "$licenses/glfw"
install -m 644 "$build/sources/boost-1.91/LICENSE_1_0.txt" "$licenses/boost"
install -m 644 "$src/3rdparty/ffmpeg/LICENSE.txt" "$licenses/ffmpeg"
(
    cd /
    [[ $(env -u LD_LIBRARY_PATH "$target/luojiamaster" --edition) == 'luojiamaster viewer' ]]
    env -u LD_LIBRARY_PATH ldd "$target/luojiamaster" > "$tmp/ldd.txt"
    if grep -Fq 'not found' "$tmp/ldd.txt"; then cat "$tmp/ldd.txt" >&2; exit 1; fi
    for name in avcodec swscale avutil; do
        grep -E "^\\s*lib$name\\.so[^ ]* => " "$tmp/ldd.txt" | grep -Fq " => $target/lib/"
    done
)
stage="$tmp/output"
mkdir -p "$stage"/{common,"$arch"}
write_control() {
    local base=$1 name=$2 cpu=$3 description=$4
    mkdir -p "$base/DEBIAN"
    cat > "$base/DEBIAN/control" <<CONTROL
Package: $name
Version: $version
Section: games
Priority: optional
Architecture: $cpu
Maintainer: luojiafox <team@luojiafox.invalid>
Description: $description
CONTROL
}
# Separate the two common data packages so a single archive stays below GitHub's file limit.
for event in league cup; do
    if [[ $event == league ]]; then season='2027高校联盟赛'; else season='2027超级对抗赛'; fi
    rel="测试素材/场馆仿真/$season/完整赛程"
    replay="$repo/luojiamaster_windows/$rel"
    test -s "$replay/manifest.txt"
    data="$tmp/$event"
    dest="$data/opt/luojiamaster/$rel"
    mkdir -p "$dest"
    install -m 644 "$replay/manifest.txt" "$dest/"
    while read -r car checksum || [[ -n "$car" ]]; do
        [[ "$car" =~ ^[0-9]+$ && -n "$checksum" && -s "$replay/$car.rbn" ]]
        install -m 644 "$replay/$car.rbn" "$dest/"
    done < "$replay/manifest.txt"
    name="luojiamaster-replay-$event"
    write_control "$data" "$name" all "Local replay assets for $season"
    find "$data" -exec touch -h -d "@$SOURCE_DATE_EPOCH" {} +
    dpkg-deb -Zgzip -z6 --root-owner-group --build "$data" "$stage/common/${name}_${version}_all.deb"
done
write_control "$payload" luojiamaster "$arch" "Luojiafox competition display client"
echo "Depends: luojiamaster-replay-league (= $version), luojiamaster-replay-cup (= $version), libc6 (>= 2.35), libgcc-s1, libstdc++6 (>= 11), libgl1, libopengl0, libx11-6, libxcursor1, libxi6, libxinerama1, libxrandr2, libxkbcommon0" >> "$payload/DEBIAN/control"
dpkg-deb -Zxz -z1 --root-owner-group --build "$payload" "$stage/$arch/luojiamaster_${version}_${arch}.deb"

# Replace the architecture's manifest last. Leave any previous version available for rollback.
out="$here/packages"
mkdir -p "$out/common" "$out/$arch"
(cd "$stage" && sha256sum "$arch"/*.deb common/*.deb > "$arch/SHA256SUMS")
exec 8<"$out"
flock -x 8
for deb in "$stage"/{common,"$arch"}/*.deb; do
    file="${deb#"$stage/"}"
    if [[ $file == common/* && -e "$out/$file" ]]; then
        cmp --silent "$deb" "$out/$file" || { echo "同版本的通用录像包不一致: $file" >&2; exit 1; }
        continue
    fi
    install -m 644 "$deb" "$out/$file.tmp"
    mv -f -- "$out/$file.tmp" "$out/$file"
done
install -m 644 "$stage/$arch/SHA256SUMS" "$out/$arch/SHA256SUMS.tmp"
mv -f -- "$out/$arch/SHA256SUMS.tmp" "$out/$arch/SHA256SUMS"
(cd "$out" && sha256sum -c "$arch/SHA256SUMS")
echo "Ubuntu 22.04 $arch $version 软件包已生成: $out/$arch"
