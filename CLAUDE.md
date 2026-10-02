# CLAUDE.md

Project: `bistlab`, a BIST-style low-latency trading research repo in modern C++.
`PLAN.md` is the source of truth for scope, phase order and definition of done.
Read the relevant phase section of `PLAN.md` at the start of every session.

**Current scope: Phases 0, 1, 2, 3, 5. Phase 4 (market-making research) is DEFERRED.**
Do not start Phase 4, or write anything under `strategy/`, `backtest/`, `research/`, unless the user says so.
Work one phase per branch.

## Hard rules

1. **Never fabricate benchmark numbers or BIST-specific facts.** Benchmarks are produced by running the code.
   BIST protocol details must come from the official spec PDFs in `docs/specs/` (downloaded manually by the user)
   and be cited in code comments as `[BIST-OUCH §x.y]`.
2. **No credentials, API keys, or account data in the repo.** Live trading is out of scope for all phases.
3. **Every phase ends with:** tests green, sanitizers clean, benchmark script + results committed, README section updated.
4. **If a fact about BIST is unknown, write `TODO(verify)` instead of guessing.**

Also from PLAN.md:
- Not connected to Borsa Istanbul; no claim of production low-latency experience; never redistribute vendor/exchange data.
- Do not commit market data or spec PDFs (`data/` and `docs/specs/*` are gitignored).
- Every published latency number links to a script (`bench/run_*.sh`) and a raw results file, states the clock source,
  the hardware, and the commit hash. Headline benchmarks run on Linux x86-64, not the arm64 MacBook.
- Use full histograms (HdrHistogram), not averages; avoid coordinated omission.
- No floats in the book (fixed-point price/qty). Timestamps are UTC nanoseconds; convert to Europe/Istanbul only at the edges.
- No allocation on the hot path.

## Build / test commands

Presets (see `CMakePresets.json`): `dev` (Debug), `release` (-O3 with debug info), `asan` (ASan+UBSan), `tsan`.
Build dirs are `build/<preset>`. Requires CMake >= 3.25, Ninja, a C++20 compiler (GCC 13+/Clang 16+/Apple Clang).
GoogleTest and Google Benchmark are fetched via `FetchContent` at pinned tags (network needed on first configure).

```sh
cmake --preset dev && cmake --build --preset dev && ctest --preset dev     # one preset
scripts/check.sh                 # dev + release + asan (what CI does, locally)
scripts/check.sh tsan            # any preset(s) by name
scripts/format.sh                # clang-format in place;  scripts/format.sh check = CI mode
scripts/tidy.sh                  # clang-tidy on our sources (needs clang-tidy on PATH; CI uses 18)
scripts/sanitizer_selftest.sh    # proves ASan/UBSan/TSan presets catch real bugs (not part of CI)
scripts/run_fuzz.sh [seeds] [n]  # millions of fast-vs-reference commands; raw output in docs/results/fuzz/
bench/run_orderbook.sh           # reproduces docs/design/orderbook.md (raw results in docs/results/orderbook/)
ctest --preset dev -R <regex>    # run a subset of tests
BISTLAB_FUZZ_SEEDS=50 BISTLAB_FUZZ_COMMANDS=100000 ctest --preset release -R EngineFuzz   # scale up fuzz tests
```

Notes:
- Sanitizer flags apply to all targets including dependencies (`BISTLAB_SANITIZE`); warnings and `-Werror` apply only to bistlab targets.
- New targets must call `bistlab_configure_target(<target>)` to get warnings, `-Werror` and clang-tidy.
- ASan leak detection is unsupported on macOS; CI enables `detect_leaks=1` on Linux.
- Never quote numbers from CI runners or the smoke benchmark as results.

## Phase 1 layout (matching engines)

- `docs/design/matching-semantics.md` is the spec; code cites it as `[SEM §x]`. Change the spec, the
  reference engine, the fast engine and the golden digests (`tests/matching/determinism_test.cpp`) together.
- `include/bistlab/matching/reference_engine.hpp`: slow oracle. Do not optimize it.
- `include/bistlab/matching/fast_engine.hpp` + `include/bistlab/book/`: fast engine over a fixed pool, id map and
  a pluggable level store; `DefaultEngine` is the store chosen in `docs/design/orderbook.md`.
- `include/bistlab/testing/` + `src/testing/`: portable RNG, command generator, differential fuzz harness.
- Hot path (`FastEngine::process`) must not allocate: `tests/alloc/` (separate executable that replaces
  global `operator new`) enforces it. Keep new hot-path code allocation-free.
- Benchmark numbers in docs come only from `bench/run_orderbook.sh` output committed next to them; never type
  a measured number into prose. Headline runs must be on Linux x86-64: the primary committed run is a GCP c2-standard-4 VM (shared host, not bare metal); the macOS arm64 run is secondary.

## Code conventions

- C++20; keep code C++17-compatible where cheap. Format with `.clang-format`, lint with `.clang-tidy`.
- Headers in `include/bistlab/<module>/`, sources in `src/`, tests in `tests/`, benchmarks in `bench/`.
- Add new test/bench files to the relevant `CMakeLists.txt`.
