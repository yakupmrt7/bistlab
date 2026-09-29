#!/usr/bin/env bash
# Proves the sanitizer presets actually detect bugs: builds tiny deliberately-buggy
# programs (tests/sanitizer_selftest/) and asserts each one fails with the expected
# sanitizer report. A clean control program must pass, so a failure can't be blamed
# on the environment.
#
# The buggy programs are only built when BISTLAB_BUILD_SANITIZER_SELFTEST=ON, which
# only this script sets, in separate build dirs (build/selftest-<preset>). They are
# never part of the default build, ctest or CI.
#
# Usage: scripts/sanitizer_selftest.sh [asan|tsan|all]   (default: all)
set -uo pipefail
cd "$(dirname "$0")/.."

which_presets="${1:-all}"
case "$which_presets" in
  all) presets=(asan tsan) ;;
  asan | tsan) presets=("$which_presets") ;;
  *) echo "usage: $0 [asan|tsan|all]" >&2; exit 2 ;;
esac

mkdir -p build
failures=0
pass() { echo "  PASS  $*"; }
fail() { echo "  FAIL  $*"; failures=$((failures + 1)); }

# expect_report <preset> <program> <expected-regex>
expect_report() {
  local preset=$1 prog=$2 pattern=$3 out rc
  out=$("build/selftest-$preset/sanitizer_selftest/selftest_$prog" 2>&1)
  rc=$?
  if [[ $rc -eq 0 ]]; then
    fail "$preset/$prog: exited 0, expected a failure"
  elif ! grep -Eq "$pattern" <<<"$out"; then
    fail "$preset/$prog: exit $rc but report did not match /$pattern/"
    sed 's/^/        | /' <<<"$out" | head -15
  else
    pass "$preset/$prog: exit $rc, report matched /$pattern/"
  fi
}

expect_clean() {
  local preset=$1 out rc
  out=$("build/selftest-$preset/sanitizer_selftest/selftest_clean" 2>&1)
  rc=$?
  if [[ $rc -ne 0 ]] || grep -Eq "Sanitizer|runtime error" <<<"$out"; then
    fail "$preset/clean: control failed (exit $rc)"
    sed 's/^/        | /' <<<"$out" | head -15
  else
    pass "$preset/clean: control exited 0 with no report"
  fi
}

for preset in "${presets[@]}"; do
  echo "=== $preset ==="
  dir="build/selftest-$preset"
  if ! cmake --preset "$preset" -B "$dir" \
      -DBISTLAB_BUILD_SANITIZER_SELFTEST=ON \
      -DBISTLAB_BUILD_TESTS=OFF -DBISTLAB_BUILD_BENCHMARKS=OFF >"$dir.configure.log" 2>&1 \
    || ! cmake --build "$dir" >"$dir.build.log" 2>&1; then
    echo "  build failed; see $dir.configure.log / $dir.build.log" >&2
    failures=$((failures + 1))
    continue
  fi

  # Same halt-on-error settings as the test presets; report goes to stderr.
  export ASAN_OPTIONS="halt_on_error=1:detect_stack_use_after_return=1"
  export UBSAN_OPTIONS="halt_on_error=1:print_stacktrace=1"
  export TSAN_OPTIONS="halt_on_error=1"

  expect_clean "$preset"
  if [[ $preset == asan ]]; then
    expect_report asan uaf "AddressSanitizer: heap-use-after-free"
    expect_report asan overflow "runtime error: signed integer overflow"
  else
    expect_report tsan race "ThreadSanitizer: data race"
  fi
done

echo
if [[ $failures -eq 0 ]]; then
  echo "sanitizer self-test: all checks passed"
else
  echo "sanitizer self-test: $failures check(s) FAILED" >&2
  exit 1
fi
