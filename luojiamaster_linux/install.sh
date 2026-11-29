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
mapfile -t entries < "$manifest"
[[ ${#entries[@]} == 1 ]]
read -r digest file <<< "${entries[0]}"
[[ "$file" =~ ^$arch/luojiamaster_[0-9][a-zA-Z0-9.+:~-]*_${arch}\.deb$ ]]
client_deb="$PWD/$file"
as_root=()
[[ $EUID == 0 ]] || as_root=(sudo)
# Jammy's APT can reject local paths with --no-download during the install step.
# Check the installed system dependencies before changing the local package.
empty=$(mktemp -d)
trap 'rmdir -- "$empty"' EXIT
apt-get --simulate --no-download --no-remove --allow-downgrades \
    -o Dir::Etc::sourcelist=/dev/null -o Dir::Etc::sourceparts="$empty" \
    -o Dir::State::Lists="$empty" install "$client_deb"
"${as_root[@]}" dpkg -i "$client_deb"
# Retire only the old package-managed recordings after the upgrade succeeds.
retired=()
for pkg in luojiamaster-replay-cup luojiamaster-replay-league; do
    if [[ $(dpkg-query -W -f='${db:Status-Status}' "$pkg" 2>/dev/null || true) == installed ]]; then
        retired+=("$pkg")
    fi
done
if [[ ${#retired[@]} -gt 0 ]]; then "${as_root[@]}" dpkg --remove "${retired[@]}"; fi
/opt/luojiamaster/luojiamaster --version
echo '从应用菜单打开 luojiamaster，选择「本地测试」。'
