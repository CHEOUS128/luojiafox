#!/usr/bin/env bash
# Build natively on Ubuntu 22.04. The package is produced only after CTest passes.
set -euo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd -P)
repo=$(dirname -- "$here")
src="$repo/luojiamaster/源码"
deps="$src/3rdparty_downloads"
. /etc/os-release
[[ "$ID" == ubuntu && "$VERSION_ID" == 22.04 ]] || { echo "请在 Ubuntu 22.04 内构建。" >&2; exit 1; }
arch=$(dpkg --print-architecture)
case "$arch:$(uname -m)" in amd64:x86_64|arm64:aarch64) ;; *) echo "需要原生 amd64 或 arm64 Ubuntu 用户空间。" >&2; exit 1;; esac
build=${LUOJIA_BUILD_DIR:-"$HOME/.cache/luojiamaster-build/$arch"}
mkdir -p "$build"
build=$(cd "$build" && pwd -P)
[[ "$build" != *[[:space:]]* ]] || { echo "FFmpeg 的构建目录不能含空格，请设置 LUOJIA_BUILD_DIR。" >&2; exit 1; }
jobs=${CMAKE_BUILD_PARALLEL_LEVEL:-2}
archive_dir="$deps/_archives"
mkdir -p "$build/archives" "$build/sources"

unpack() {
    local file=$1 digest=$2 url=$3 dest=$4 archive="$archive_dir/$1"
    if [[ ! -f "$archive" ]]; then
        archive="$build/archives/$file"
        if [[ ! -f "$archive" ]]; then
            curl --fail --location --retry 3 --output "$archive.tmp" "$url"
            mv -- "$archive.tmp" "$archive"
        fi
    fi
    printf '%s  %s\n' "$digest" "$archive" | sha256sum --check --status || { echo "压缩包校验失败: $archive" >&2; exit 1; }
    if [[ ! -f "$dest/.luojia-$digest" ]]; then
        local fresh
        fresh=$(mktemp -d "$build/sources/unpack.XXXXXXXX")
        tar -xf "$archive" --strip-components=1 -C "$fresh"
        touch "$fresh/.luojia-$digest"
        [[ ! -e "$dest" ]] || { echo "构建缓存内容不一致，请改用新的 LUOJIA_BUILD_DIR: $dest" >&2; exit 1; }
        mv -- "$fresh" "$dest"
    fi
}

boost="$build/sources/boost-1.91"
glfw="$build/sources/glfw-3.4"
ffsrc="$build/sources/ffmpeg-8.1"
unpack boost-1.91.0-1-cmake.tar.xz cc5dc5006ecbdf0051f90979be31b4eee5987d9ae14ae9fb9c03cfa43fa3cdad \
    https://github.com/boostorg/boost/releases/download/boost-1.91.0-1/boost-1.91.0-1-cmake.tar.xz "$boost"
unpack glfw-3.4.tar.gz c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01 \
    https://codeload.github.com/glfw/glfw/tar.gz/refs/tags/3.4 "$glfw"
unpack FFmpeg-n8.1.tar.gz dd308201bb1239a1b73185f80c6b4121f4efdfa424a009ce544fd00bf736bb2e \
    https://codeload.github.com/FFmpeg/FFmpeg/tar.gz/refs/tags/n8.1 "$ffsrc"

ff="$build/ffmpeg-prefix"
if [[ ! -f "$ff/.ready" ]]; then
    (
        cd "$ffsrc"
        # The GitHub tag archive lacks VERSION. Avoid picking up a parent Git revision.
        [[ $(cat RELEASE) == 8.1 ]]
        printf '8.1\n' > VERSION
        ./configure --prefix="$ff" --disable-everything --disable-autodetect --disable-programs \
            --disable-doc --disable-network --disable-static --enable-shared --enable-pic \
            --disable-avdevice --disable-avformat --disable-avfilter --disable-swresample \
            --enable-avcodec --enable-avutil --enable-swscale \
            --enable-decoder=h264,hevc --enable-parser=h264,hevc
        make -j "$jobs"
        make install
        touch "$ff/.ready"
    )
fi

cmake -S "$src" -B "$build/client" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DFETCHCONTENT_FULLY_DISCONNECTED=ON "-DFETCHCONTENT_SOURCE_DIR_GLFW=$glfw" \
    "-DFETCHCONTENT_SOURCE_DIR_BOOST=$boost" "-DLUOJIA_FFMPEG_PREFIX=$ff" -DBUILD_TESTING=ON
tests_file="$build/client/registered-tests.json"
ctest --test-dir "$build/client" --show-only=json-v1 > "$tests_file"
mapfile -t targets < <(python3 -c 'import json,sys; print("\n".join(t["name"] for t in json.load(open(sys.argv[1]))["tests"]))' "$tests_file")
[[ ${#targets[@]} -gt 0 && -n "${targets[0]}" ]]
cmake --build "$build/client" --parallel "$jobs" --target luojiamaster "${targets[@]}"
ctest --test-dir "$build/client" --output-on-failure --no-tests=error --output-junit "$build/ctest.xml"
[[ $("$build/client/luojiamaster" --edition) == 'luojiamaster viewer' ]]
version=$(cat "$src/VERSION")
bash "$here/package.sh" "$build" "$arch" "$version"
