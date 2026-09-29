#!/usr/bin/env bash
# Run clang-tidy over our own translation units using the dev preset's compile database.
set -euo pipefail
cd "$(dirname "$0")/.."

cmake --preset dev >/dev/null
files=$(git ls-files '*.cpp' '*.cc' ':!tests/sanitizer_selftest')
[[ -z "$files" ]] && exit 0

extra=()
if [[ "$(uname)" == "Darwin" ]]; then
  # A standalone clang-tidy (e.g. from pip/brew llvm) does not know the Apple SDK paths.
  sdk=$(xcrun --show-sdk-path)
  extra+=(--extra-arg=-isysroot --extra-arg="$sdk" --extra-arg=-isystem --extra-arg="$sdk/usr/include/c++/v1")
fi

# shellcheck disable=SC2086
clang-tidy -p build/dev --warnings-as-errors='*' "${extra[@]}" $files
