#!/usr/bin/env bash
set -euo pipefail
installed=()
for pkg in luojiamaster luojiamaster-replay-cup luojiamaster-replay-league; do
    if [[ $(dpkg-query -W -f='${db:Status-Status}' "$pkg" 2>/dev/null || true) == installed ]]; then
        installed+=("$pkg")
    fi
done
[[ ${#installed[@]} != 0 ]] || { echo 'luojiamaster 已卸载。'; exit 0; }
if [[ $EUID == 0 ]]; then dpkg --remove "${installed[@]}"; else sudo dpkg --remove "${installed[@]}"; fi
echo 'luojiamaster 已卸载，个人设置和日志仍在用户目录。'
