#!/usr/bin/env bash
# Usage: scripts/format.sh        -> reformat in place
#        scripts/format.sh check  -> fail if anything would change (CI mode)
set -euo pipefail
cd "$(dirname "$0")/.."

files=$(git ls-files '*.cpp' '*.hpp' '*.h' '*.cc')
[[ -z "$files" ]] && exit 0
if [[ "${1:-}" == "check" ]]; then
  # shellcheck disable=SC2086
  clang-format --dry-run --Werror $files
else
  # shellcheck disable=SC2086
  clang-format -i $files
fi
