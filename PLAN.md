# BIST-Style Low-Latency Trading Research Repo: Implementation Plan

Working title: `bistlab` (rename freely).
Audience: me + Claude Code. This file is the source of truth for scope, order of work, and definition of done.

**Current scope: Phases 0, 1, 2, 3 and 5. Phase 4 (market-making research) is DEFERRED** until there is suitable BIST data or a clear decision on using other data. Phase 4 text is kept below for later reference only; Claude Code must not start it unless I say so.

---

## 0. Positioning (read first)

**What this repo is:** an open, reproducible research/engineering project that rebuilds the core components of an exchange-connected trading stack in modern C++ (order book, matching engine, binary feed parser, order-entry gateway, simulated exchange) and benchmarks them honestly. A market-making backtester is a possible later extension (Phase 4, deferred).

**What this repo is NOT:**
- Not connected to Borsa Istanbul (BIST). Live BIST access requires a licensed intermediary/member plus protocol certification. Out of scope.
- Not a claim of production low-latency experience. All latency numbers come from committed, reproducible benchmark runs on stated hardware.
- Not a place to redistribute vendor or exchange data.

**Why it exists:** to build demonstrable C++/Linux/networking/concurrency skills on the same architecture a BIST market maker uses (FIX/OUCH order entry, ITCH-style market data, matching, session/risk handling), with honest benchmarks and tests.

**Hard rules for Claude Code (also copy into `CLAUDE.md`):**
1. Never fabricate benchmark numbers or BIST-specific facts. Benchmarks are produced by running the code; BIST protocol details must come from the official spec PDFs in `docs/specs/` (I download them manually) and be cited in code comments as `[BIST-OUCH §x.y]`.
2. No credentials, API keys, or account data in the repo. Live trading is out of scope for all phases below.
3. Every phase ends with: tests green, sanitizers clean, benchmark script + results committed, README section updated.
4. If a fact about BIST is unknown, write `TODO(verify)` instead of guessing.

---

## 1. Data reality check: how do we actually get BIST data?

| Source | What you get | Access | Use in this repo |
|---|---|---|---|
| **BISTECH ITCH (MBO, tick-by-tick, multicast) + GLIMPSE snapshot** | Full order-level feed | Only for co-location customers; cannot leave the colo and cannot be redistributed. Real-time/historical ITCH is obtained by contacting the exchange | **Not available to me.** Implement the codec from the public spec PDF and test on synthetic data |
| **TIP (MBP, price-level)** | Aggregated depth | Data vendors under an exchange data-distribution agreement | Not directly; vendors below |
| **Vendors (dxFeed, ICE, TNS, others)** | dxFeed lists L1/L1+/L2 (10 levels), real-time, 15-min delayed, historical tick to previous trading day, market replay. ICE lists MBP L2 and up to 15y of tick history. TNS is connectivity | Paid, licensed, redistribution restricted. Verify current products/pricing | Optional later, only if licensing fits a private research use |
| **Exchange public data / datastore** (`datastore.borsaistanbul.com`, "Historical Data Sales") | Aggregated bulletins, daily stats, historical files | Some public, some sold | Optional daily-level context only; not microstructure |
| **Nasdaq TotalView-ITCH 5.0 public samples** (`emi.nasdaq.com/ITCH/`) | Real full-order-level data, gzip binary; Nasdaq BX/PSX files are small (hundreds of MB), full Nasdaq days ~4-5 GB compressed | Free samples | **Primary dev/benchmark feed for Phase 2.** Same *concept* as BIST ITCH (BISTECH is Genium-based, so message set and layout differ; do not assume identical) |
| **My own collector data** (Binance spot/futures, Polymarket CLOB, Chainlink; GCS bucket, EU copy) | Real L2/trade streams, ~300 GB | Mine | Not used in the current scope. Only relevant if Phase 4 is revived (crypto results do not transfer to BIST) |
| **Broker APIs / retail terminals** | Delayed or L1/L2 for retail | Broker-dependent | Not needed |

**Decision:** develop against Nasdaq ITCH 5.0 samples for the feed/book pipeline, and synthetic BISTECH-format streams for the BIST-specific codecs. Keep the protocol layer behind interfaces so BISTECH ITCH/OUCH codecs can be added from the official specs without touching the engine. Strategy research (Phase 4) is deferred; if revived, the options are buying BIST tick data from a vendor, using own crypto data (results will not transfer to BIST), or a synthetic BIST-rules market (infrastructure test only).

**Official BIST docs to download manually into `docs/specs/`** (Borsa Istanbul > Technology > Technical Documents): BISTECH ITCH spec, GLIMPSE spec, OUCH spec (equities + derivatives certification programs), FIX 5.0 SP2 spec, "Concept of Throttling FIX & OUCH API". Claude Code should read these PDFs before writing any BIST-specific codec.

---

## 2. Latency: what we can and cannot claim

**Published BIST reference points (context only, not something we replicate):**
- Co-located round trip (software + network) is quoted around 60 us over OUCH and ~100 us over FIX under normal conditions.
- Exchange time service: NTP ~1 ms, PTP ~100 ns sensitivity; co-located members are advised to use PTP.
- BIST is Nasdaq Genium INET based; capacity quoted at 100k orders/sec.

**What we measure in this repo (all software-internal, reproducible):**
- Parse latency per ITCH message (ns/msg, msgs/sec).
- Book update latency (add/cancel/execute/replace) p50/p99/p99.9/max.
- Feed-event-in to book-updated latency end to end inside the replay harness (tick-to-quote is deferred with Phase 4).
- Gateway encode + loopback round trip against the simulated exchange (localhost/TCP, then optionally two Linux hosts).

**Methodology rules:**
- Use `std::chrono::steady_clock` or `rdtsc` with calibration; report clock source.
- Record full histograms (HdrHistogram), not just averages. Avoid coordinated omission: replay at a fixed target rate and measure from *intended* send time.
- Pin threads, warm caches, fix CPU governor, disable turbo variance where possible; document the box.
- Dev machine is a MacBook (Apple Silicon, arm64): fine for correctness and rough perf, but **run headline benchmarks on a Linux x86-64 VM** (GCP is already available) and state instance type. Linux-only tools (`perf`, `taskset`, `isolcpus`, huge pages, eBPF) apply there.
- Every published number links to a script (`bench/run_*.sh`) and a raw results file.

---

## 3. Repo layout

```
bistlab/
  CLAUDE.md                 # rules above + build/test commands
  README.md                 # honest positioning + results tables
  docs/
    specs/                  # BIST + Nasdaq spec PDFs (not committed if licensing unclear; add to .gitignore and list in docs/SPECS.md)
    design/                 # short design notes per phase
    results/                # benchmark outputs, plots
  cmake/ CMakeLists.txt
  include/bistlab/
    core/                   # price/qty types, ring buffers, time, logging
    book/                   # limit order book
    matching/               # matching engine
    feed/                   # ITCH codecs (nasdaq50, bistech), replay
    gateway/                # OUCH codec, FIX wrapper, session, throttling
    sim/                    # simulated exchange
    strategy/               # (deferred, Phase 4) quoting models, risk
    backtest/               # (deferred, Phase 4) event-driven backtester, fill models
  src/ tools/ tests/ bench/
  research/                 # (deferred, Phase 4) python: data adapters, notebooks, plots
  scripts/
```

Tooling: C++20 (posting asks C++17+; keep code C++17-compatible where cheap), CMake, GoogleTest or Catch2, Google Benchmark, clang-tidy, ASan/UBSan/TSan builds, GitHub Actions CI, clang-format. Python only for research/plots/data prep.

---

## 4. Phases

### Phase 0: Scaffold (0.5 day)
- CMake project, presets (`dev`, `release`, `asan`, `tsan`), CI running build + tests + sanitizers.
- `CLAUDE.md` with the hard rules and commands.
- Fixed-point price/qty types (no floats in the book), tick-size abstraction, nanosecond timestamp type with explicit timezone note (BIST is Europe/Istanbul; store UTC ns, convert only at edges).
**Done when:** CI green on an empty test and a trivial benchmark.

### Phase 1: Limit order book + matching engine (item 1)
**Scope**
- Price-time priority book: add, cancel, replace (modify), market, limit, IOC, FOK; self-trade handling as a documented choice.
- Book data structure comparison (documented, benchmarked): sorted vector of levels vs intrusive linked levels + hash map by order id vs array-indexed price levels. Pick with evidence.
- Matching engine emits deterministic events (Accepted, Rejected, Trade, Canceled, Replaced) with sequence numbers.
- Memory: pre-allocated pools/arena for orders, no allocation on the hot path; measure with allocation counters.
**Tests**
- Unit tests for every order type and edge case (partial fills, cross-level sweeps, cancel-after-fill).
- Property/fuzz tests vs a slow, obviously-correct reference implementation (Python or simple C++), random order streams, compare full event logs.
- Determinism test: same input -> byte-identical output.
**Bench:** orders/sec and per-op latency histograms per operation mix (add-heavy, cancel-heavy, sweep-heavy).
**Done when:** fuzz agrees with reference over millions of events; benchmark script + results committed; design note explains the chosen structure with data.

### Phase 2: ITCH parser + replay (item 2)
**2a. Nasdaq ITCH 5.0 (real data, available now)**
- Zero-copy decoder over mmap'd file, message-by-message dispatch, big-endian field handling per the Nasdaq spec, symbol filtering.
- Book reconstruction per symbol using Phase 1 book; validate against known invariants (no crossed book after a message except allowed auction states, order counts, trade totals) and against a public reference implementation's CSV output on the same file for a chosen symbol.
- Replay tool: file -> SPSC lock-free ring buffer -> book thread. Modes: max speed, fixed rate (e.g. N msgs/sec) with latency measured from intended time.
- Report: msgs/sec single-thread, pipeline mode, p99/p99.9 book-update latency under load.
**2b. BISTECH ITCH/GLIMPSE codec (from spec, no real data)**
- Read the BIST ITCH and GLIMPSE spec PDFs; implement codec behind the same `IFeedDecoder` interface. Mark every layout decision with a spec section reference; `TODO(verify)` for anything ambiguous.
- Build a *synthetic BISTECH ITCH generator* (from the same spec) to produce test streams, including packet gaps to exercise the rewinder/GLIMPSE recovery logic (sequence gap detection, snapshot + replay catch-up).
- State clearly in README that 2b is validated on synthetic data only.
**Done when:** 2a reproduces a public reference book on a full sample day; 2b round-trips generator -> decoder -> book; recovery test passes; benchmark results committed.

### Phase 3: Order-entry gateway + simulated exchange (item 3)
- **Simulated exchange:** wraps the Phase 1 engine behind TCP listeners; applies configurable latency, throttling (order-to-trade style limits, configurable since the current BIST OTR must be verified), cancel-on-disconnect, and session rules.
- **OUCH-style gateway:** binary codec built from the BIST OUCH spec (equities and derivatives variants differ; start with one), sequence handling, heartbeat, reject handling, encode/decode benchmarks.
- **FIX:** use QuickFIX (or another proven engine) for transport; implement the order lifecycle (NewOrderSingle, cancel/replace, ExecutionReport handling idempotently across resends) against the simulator. BIST FIX facts to encode: FIX 5.0 SP2, session lifetime of one trading day, ISO-8859-9 character set (all `TODO(verify)` against the spec PDF before hardcoding).
- Client-side order state machine with strict transition tests (no impossible transitions, idempotent report application).
- Latency harness: gateway encode -> simulator ack, loopback and two-host Linux run; histograms.
**Done when:** a scripted session (login, orders, cancels, fills, disconnect with cancel-on-disconnect, throttle breach) passes end-to-end; codec fuzz tests (malformed frames) do not crash under ASan/UBSan.

### Phase 4: Market-making research (item 4) — DEFERRED, NOT IN CURRENT SCOPE
> Skipped for now. Reason: no access to real BIST order-level data, and results on crypto data would not transfer to BIST (different tick sizes, sessions, OTR limits, fees, participants). Revive only after a decision on data: (1) vendor BIST tick/L2 data if licensing allows, (2) own crypto data with an explicit "method demo, not BIST edge" framing, or (3) a synthetic BIST-rules market as an infrastructure test. The text below is kept for reference.

**4a. Data + replay**
- Adapter from my collector's Parquet/GCS data to the event format used by the backtester (book snapshots/deltas + trades). Work on a sampled subset locally; heavy runs on a big VM (the collector VMs are too small to train on and the dataset does not fit on the laptop).
- Data quality checks first: gaps, out-of-order timestamps, duplicate messages, exchange vs local timestamps, clock offset. Write findings to `docs/results/data_quality.md`.
**4b. Backtester**
- Event-driven simulator: strategy sees only past events; explicit latency model (decision latency + network latency) so quotes act on stale books.
- Fill model with queue-position assumptions (at minimum: pessimistic "fill only when traded through" and a probabilistic queue model) and a clear statement of which is used where. Report both.
- Fees/rebates configurable; inventory and risk limits enforced in the loop.
**4c. Strategies (in order, stop when evidence says stop)**
1. Baseline symmetric quoting around mid with fixed half-spread.
2. Inventory-skewed quoting (Avellaneda-Stoikov-style reservation price and spread).
3. Add microprice/imbalance signal to shift quotes; add a "don't quote when toxic" filter.
4. Optional: selectivity/meta-labeling on which quotes to leave up (my existing research direction).
**4d. Risk hub + TCA**
- Real-time PnL, inventory, delta exposure, limit checks, auto-shutdown on breach (kill switch tested).
- Markout analysis (adverse selection at several horizons), spread capture, fill ratio, order-to-trade ratio (so the OTR-limit story is measurable), latency sensitivity curve (PnL vs added latency).
**Validation (pre-registered):** write hypotheses and kill criteria in `research/PREREG.md` *before* running: e.g. "strategy 2 must beat strategy 1 on inventory-adjusted PnL out of sample across at least N days and both regimes, else discard." Walk-forward splits by date, no parameter tuning on the test window, report distributions not a single equity curve, include a null baseline (random quoting).
**Done when:** results tables + plots reproducible from one command; negative results reported honestly.

### Phase 5: Write-up and publish
- README: architecture diagram, results tables (with hardware + commit hash), limitations section, "what would change with real BIST access."
- `docs/design/` notes: book structure decision, feed recovery, gateway state machine, fill model assumptions.
- Reproduce-from-scratch instructions (data download commands for Nasdaq samples; synthetic generator). A "Future work" section lists the deferred market-making research and its data options.
- Repo hygiene: license, no vendor data, no secrets, pinned deps, CI badge.

### Optional appendices (only after Phases 1-4)
- **Hardware track:** ITCH-style parser in Verilog/Verilator simulation (ties into my FPGA study); compare against the C++ parser on the same messages.
- **Linux systems track:** kernel-bypass or io_uring experiments, huge pages, CPU isolation, NIC timestamping, on a Linux box; report deltas honestly, including when they do not help.

---

## 5. Working with Claude Code

**Session pattern:** one phase per branch; start each session with "read CLAUDE.md, docs/design/, and the phase section of PLAN.md"; end with a summary of tests, sanitizer status, and new benchmark numbers with file paths.

**First prompts (copy-paste):**
- Phase 0: "Read PLAN.md sections 0-3. Scaffold the repo: CMake presets, GoogleTest, Google Benchmark, clang-tidy/format, ASan/UBSan/TSan, GitHub Actions, CLAUDE.md with the hard rules. Do not write any domain code yet."
- Phase 1: "Implement Phase 1 per PLAN.md. First write the reference implementation and the fuzz harness, then the fast book. Compare at least two level-storage designs with benchmarks before choosing one."
- Phase 2a: "Implement Nasdaq ITCH 5.0 decoding and book reconstruction per Phase 2a. Sample file is at `data/...`. Validate against the invariants listed and produce the replay tool and latency report."

**Review checklist per phase:** correctness tests first, then sanitizers, then benchmarks; check no hot-path allocations; check every BIST-specific claim has a spec reference or `TODO(verify)`.

---

## 6. Risks and open questions

- **Spec details unknown until PDFs are read:** BISTECH ITCH/OUCH message layouts and equities-vs-derivatives differences. Do not code from memory.
- **Current BIST rules:** the order-to-trade ratio for equities was reported lowered from 5:1 to 3:1 until further notice; trading hours and tick-size tables must be taken from exchange sources at implementation time, not hardcoded from old articles.
- **Data licensing:** vendor/exchange data is licensed; do not commit it or redistribute derived raw data. Check Nasdaq sample-file terms before publishing anything derived from them.
- **Legal/regulatory:** automated orders on BIST must go through a licensed intermediary; nothing here trades on BIST. Any live crypto experiment is a separate, explicitly opt-in decision outside this repo's phases.
- **Fill-model risk (only if Phase 4 is revived):** backtest market making is very sensitive to queue and latency assumptions; the write-up must show sensitivity, not one number.
- **Scope creep:** Phases 1-3 are the C++ evidence. Phase 4 is deferred. If time is short, finish 1 and 2a with excellent benchmarks and tests before touching 3.

---

## 7. Suggested order and rough effort

1. Phase 0 + Phase 1 (order book + matching): core C++ evidence, do first.
2. Phase 2a (Nasdaq ITCH replay + benchmarks): most showable artifact.
3. Phase 3 (simulated exchange + OUCH/FIX gateway).
4. Phase 2b (BISTECH ITCH/GLIMPSE codec from spec, synthetic data), then Phase 5 (write-up).
5. Phase 4 stays deferred until a data decision is made.

Publish early: a public repo with Phase 0-2a done and honest README is already a strong portfolio signal; keep extending afterwards.
