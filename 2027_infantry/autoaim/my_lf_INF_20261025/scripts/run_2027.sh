#!/usr/bin/env bash
# Launch only this copy and its explicit configuration. No historical fallback.
set -euo pipefail
project_root="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)"
config="${1:-$project_root/configs/standard3.yaml}"
if [[ "$config" != /* ]]; then config="$project_root/$config"; fi
binary="$project_root/build/standard_mpc"
if [[ ! -x "$binary" ]]; then
  printf '2027 program has not been built: %s\n' "$binary" >&2
  exit 2
fi
if [[ ! -f "$config" ]]; then
  printf '2027 configuration not found: %s\n' "$config" >&2
  exit 2
fi
cd -- "$project_root"
printf '2027 entry: %s\nconfiguration: %s\n' "$binary" "$config" >&2
exec "$binary" "$config"
