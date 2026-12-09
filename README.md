# bistlab

A BIST-style low-latency trading research repo in modern C++ (order book, matching engine,
ITCH-style feed parser, order-entry gateway, simulated exchange), benchmarked honestly.

**Status: Phase 1 (limit order book + matching engine) implemented on branch `phase-1`. Phases 2, 3
and 5 not started; Phase 4 deferred.**

This project is not connected to Borsa Istanbul, does not trade, and makes no claim of production
low-latency experience. See `PLAN.md` for scope and `CLAUDE.md` for build/test commands.

```sh
cmake --preset dev && cmake --build --preset dev && ctest --preset dev
```

## Phase 1: order book and matching engine

- **Spec**: [`docs/design/matching-semantics.md`](docs/design/matching-semantics.md): price-time priority,
  Limit/Market/IOC/FOK, cancel, replace (loses priority unless a pure size reduction at the same price),
  cancel-newest self-trade prevention. Generic exchange semantics, not a claim about BIST's engine.
- **Engines**: a slow reference engine (oracle) and a fast engine over a preallocated order pool with two
  level-storage designs, compared in [`docs/design/orderbook.md`](docs/design/orderbook.md).
- **Verification**: typed scenario tests, differential fuzz of the fast engines against the reference
  (complete event logs and book state incl. queue order), byte-identical determinism tests with golden
  digests, an allocation-counting test proving no heap allocation on the hot path, and ASan/UBSan/TSan in CI.
- **Results**: raw benchmark output is in `docs/results/orderbook/` (headline: Linux x86-64 GCP c2-standard-4 VM;
  secondary: Apple M3) and fuzz output in `docs/results/fuzz/`. The VM is a shared-host cloud instance, not
  bare metal, so no tail-latency claim is made; numbers live only in the generated tables of
  [`docs/design/orderbook.md`](docs/design/orderbook.md), not in this README.

## License

MIT, see [`LICENSE`](LICENSE). The license covers this repository's code and docs only; it does not
cover exchange specifications or market data, which are not included in the repo.
