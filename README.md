# bistlab

A BIST-style low-latency trading research repo in modern C++ (order book, matching engine,
ITCH-style feed parser, order-entry gateway, simulated exchange), benchmarked honestly.

**Status: Phase 0 (scaffold) only. There is no domain code and there are no results yet.**

This project is not connected to Borsa Istanbul, does not trade, and makes no claim of production
low-latency experience. See `PLAN.md` for scope and `CLAUDE.md` for build/test commands.

```sh
cmake --preset dev && cmake --build --preset dev && ctest --preset dev
```
