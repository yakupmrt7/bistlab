#!/usr/bin/env bash
# Differential fuzz of both fast engines against the reference engine over millions of commands.
# Writes the raw output (with commit and environment) to docs/results/fuzz/<os>-<arch>.txt.
#
#   scripts/run_fuzz.sh [seeds] [commands_per_seed]     (defaults: 16 seeds x 250000 commands)
#
# Total compared commands = seeds x 7 profiles x commands x 2 engines. Exit status is that of
# fuzz_engine: non-zero on any mismatch (the replayable report goes to stderr).
set -euo pipefail
cd "$(dirname "$0")/.."

seeds="${1:-16}"
commands="${2:-250000}"
label="$(uname -s | tr '[:upper:]' '[:lower:]')-$(uname -m)"
out="docs/results/fuzz/$label.txt"

cmake --preset release >/dev/null
cmake --build --preset release --target fuzz_engine

{
  echo "date_utc: $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "commit: $(git rev-parse HEAD)"
  if [[ -n "$(git status --porcelain -- . ':!docs')" ]]; then echo "tree: DIRTY (uncommitted code changes)"; else echo "tree: clean"; fi
  echo "uname: $(uname -srm)"
  echo "compiler: $(c++ --version | head -1)"
  echo "command: build/release/tools/fuzz_engine --seeds $seeds --commands $commands"
  echo "----"
  build/release/tools/fuzz_engine --seeds "$seeds" --commands "$commands"
} 2>&1 | tee "$out"
