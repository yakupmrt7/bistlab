#!/usr/bin/env bash
# Run the same checks CI runs. Usage: scripts/check.sh [preset...]
# Default: dev release asan (tsan opt-in: scripts/check.sh tsan).
set -euo pipefail
cd "$(dirname "$0")/.."

presets=("$@")
[[ ${#presets[@]} -eq 0 ]] && presets=(dev release asan)

for p in "${presets[@]}"; do
  echo "=== preset: $p ==="
  cmake --preset "$p"
  cmake --build --preset "$p"
  ctest --preset "$p"
done
