#!/usr/bin/env bash
# Install from the offline directory chosen by the team member.
set -euo pipefail
here=$(cd -- "$(dirname -- "$0")" && pwd -P)
. /etc/os-release
[[ "$ID" == ubuntu && "$VERSION_ID" == 22.04 ]] || { echo "此包适用于 Ubuntu 22.04 桌面版。" >&2; exit 1; }
arch=$(dpkg --print-architecture)
case "$arch" in amd64|arm64) ;; *) echo "未提供 $arch 版本。" >&2; exit 1;; esac
cd "$here"
[[ -f "packages/$arch/SHA256SUMS" ]] || { echo "此目录缺少 $arch 的成品或校验清单，安装尚未开始。" >&2; exit 1; }
cd packages
manifest="$arch/SHA256SUMS"
sha256sum --strict -c "$manifest"
debs=()
client_deb=
while read -r digest file; do
    # Only install the three files from this release manifest.
    [[ "$file" =~ ^($arch|common)/[a-z0-9][a-z0-9._+-]+\.deb$ ]]
    if [[ $file == "$arch/"* ]]; then client_deb="$PWD/$file"; else debs+=("$PWD/$file"); fi
done < "$manifest"
[[ ${#debs[@]} == 2 && -n "$client_deb" ]]
debs+=("$client_deb")
as_root=()
[[ $EUID == 0 ]] || as_root=(sudo)
# Jammy's APT can reject local paths with --no-download during the install step.
# Resolve against installed packages and our three archives before modifying anything.
empty=$(mktemp -d)
trap 'rmdir -- "$empty"' EXIT
apt-get --simulate --no-download --no-remove --allow-downgrades \
    -o Dir::Etc::sourcelist=/dev/null -o Dir::Etc::sourceparts="$empty" \
    -o Dir::State::Lists="$empty" install "${debs[@]}"
"${as_root[@]}" dpkg -i "${debs[@]}"
/opt/luojiamaster/luojiamaster --version
echo '从应用菜单打开 luojiamaster，选择「本地测试」。'
