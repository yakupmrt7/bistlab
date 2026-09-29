# Matching semantics (Phase 1)

This is the specification both matching engines implement: the slow reference engine
(`include/bistlab/matching/reference_engine.hpp`) and the fast engine. Code comments cite it as
`[SEM §x]`. The fuzz harness compares the two engines' complete event logs, so anything not
written down here is not part of the contract.

**Scope and honesty note.** This is a generic price-time-priority continuous matching model chosen
for this repo. It is *not* a claim about how Borsa Istanbul's engine behaves. Several choices below
(replace priority, self-trade handling, market-order remainder handling, quantity semantics of
replace) are exactly the kind of thing that differs between venues.
`TODO(verify)`: compare each against the BIST OUCH/ITCH/matching documents in `docs/specs/` before
the gateway (Phase 3) claims BIST behaviour.

## 1. Model

One instrument, one book, two sides. Single-threaded: the engine consumes a totally ordered stream
of **commands** and produces a totally ordered stream of **events**. Same commands in → same
events out, byte for byte (see §12). There is no clock inside the engine; every event carries the
timestamp of the command that caused it.

Inputs are `Command`s (`New`, `Cancel`, `Replace`); outputs are `Event`s (`Accepted`, `Rejected`,
`Trade`, `Canceled`, `Replaced`), defined in `include/bistlab/matching/types.hpp`.

## 2. Configuration and validation

`BookConfig` = `{ tick table, min_price, max_price, max_open_orders }`.

A **limit price is acceptable** iff `min_price <= p <= max_price` and `p` is on the tick lattice
(`TickTable::is_valid`). `min_price` and `max_price` must themselves be on the lattice.

`New` is validated in this order; the first failing check produces a single `Rejected` event (no
`Accepted`) and leaves the book untouched:

1. `order_id == 0` → `InvalidOrderId`
2. `qty == 0` → `InvalidQuantity`
3. price not acceptable (Limit, Ioc, Fok only; a Market order's price field is ignored) → `InvalidPrice`
4. `order_id` equals the id of a **currently resting** order → `DuplicateOrderId`
5. resting order count `>= max_open_orders` → `CapacityExceeded` (see §9)

Ids are only unique among resting orders: once an order has fully traded or been canceled its id
may be reused.

## 3. Order types

| Type | Price | Behaviour | Remainder |
|---|---|---|---|
| `Limit` | required | trades against acceptable resting orders, then rests | rests at the back of its price level |
| `Market` | ignored (stored as 0) | trades against the opposite side at any price | canceled, reason `Unfilled` |
| `Ioc` (immediate-or-cancel) | required | like Limit, never rests | canceled, reason `Unfilled` |
| `Fok` (fill-or-kill) | required | fills completely or not at all (§5.3) | not applicable |

Only `Limit` orders ever rest. There is no stop, iceberg, auction or day/GTD handling in Phase 1.

Every order that passes validation produces exactly one `Accepted` event first, **including**
Market/Ioc/Fok orders that then trade or cancel immediately. Then come its `Trade`s, then at most
one `Canceled` for any unexecuted remainder that will not rest.

## 4. Priority

**Price-time priority.** Resting orders on a side are ordered by better price first (higher for
buys, lower for sells) and, within a price, by arrival: an order's position in its level's FIFO
queue is fixed when it is added and only changes as specified in §11.

## 5. Matching

An incoming order (a `New`, or a `Replace` that re-enters per §11.3) with side `S`, type `T`
and limit `L` matches against the opposite side.

**5.1 Which resting orders.** A resting order at price `p` is *acceptable* if the incoming order is
a Market order, or (`S = Buy` and `p <= L`) or (`S = Sell` and `p >= L`). The incoming order always
trades against the highest-priority (§4) acceptable resting order.

**5.2 Trades.** Each match produces one `Trade` event with:
- `price` = the **resting** order's price (the aggressor gets price improvement),
- `qty` = `min(aggressor remaining, resting open qty)`,
- `order_id` = aggressor, `passive_id` = resting order, `side` = the aggressor's side.

The resting order's open quantity is reduced; it is removed when it reaches zero. Matching repeats
until the aggressor's remaining quantity is zero, no acceptable resting order remains, or
self-trade prevention (§6) stops it.

**5.3 Fok.** Before any trade, a Fok order is checked: walk acceptable resting orders in priority
order accumulating open quantity. The order is *fillable* iff the accumulated quantity reaches the
order quantity **before** a resting order of the same participant is encountered (§6). If it is not
fillable the engine emits `Canceled{qty = full order qty, reason = FokUnfillable}` and does nothing
else: the book is untouched and no trades occur. If it is fillable it will trade completely
(the checked orders are exactly the ones matched) and no cancel event follows.

**5.4 Remainder.** After matching, a remaining quantity is: rested if the type is `Limit`;
otherwise canceled with reason `Unfilled` (Market/Ioc). A Limit order that hit self-trade
prevention does not rest (§6).

## 6. Self-trade handling (explicit choice: cancel-newest)

Every order carries a `participant` id. **Choice:** *cancel the incoming (aggressor) order.*
When the next resting order the aggressor would trade against has the same participant:

- no trade occurs with it;
- the aggressor's entire remaining quantity is canceled with one
  `Canceled{qty = remaining, reason = SelfTradePrevented}`;
- the aggressor does not rest, even if it is a Limit order;
- the resting order is untouched and keeps its queue position;
- trades the aggressor already executed against other participants' orders before reaching
  the own order stand.

Rationale: simplest deterministic rule with no partial modification of the passive order and no
cross-order interaction beyond the aggressor. Alternatives not implemented: cancel-oldest,
cancel-both, decrement-and-cancel. `TODO(verify)`: which modes BIST supports and their defaults.

The Fok check (§5.3) treats an own-participant order ahead of sufficient liquidity as
"not fillable", so a Fok order never trades partially and then self-trade-cancels.

## 7. Events and sequence numbers

Every emitted event, including `Rejected`, gets the next `seq` (1, 2, 3, ... with no gaps) in
emission order. Events for one command are emitted in causal order. Field usage:

| Event | order_id | passive_id | side | order_type | price | qty | old_price / old_qty | reason |
|---|---|---|---|---|---|---|---|---|
| Accepted | the order | 0 | order side | order type | limit price (0 for Market) | order qty | 0 | – |
| Rejected | id from command | 0 | – | – | – | – | – | `RejectReason` |
| Trade | aggressor | resting | aggressor side | – | trade price | traded qty | – | – |
| Canceled | the order | 0 | order side | – | order price (0 for Market) | canceled qty | – | `CancelReason` |
| Replaced | the order | 0 | order side | – | new price | new open qty | previous values | – |

Unused fields are zero/default. `ts` is always the causing command's timestamp.

## 8. Observable state

Besides the event log, both engines expose a `BookSnapshot`: per side, levels best-first, each with
its total quantity and its FIFO queue of `(id, participant, open qty)`. The fuzz harness compares
snapshots as well as events, which checks queue *order* directly rather than only through later
trades.

## 9. Capacity

`max_open_orders` bounds the number of **resting** orders. The check is made at validation time
(§2 step 5), *before* matching, so a `New` is rejected with `CapacityExceeded` when the book is
full even if it would have traded completely. This is deliberately conservative and simple, and
it lets the fast engine pre-allocate a fixed pool. `Replace` never needs a new slot.

## 10. Cancel

`Cancel{id}` on a resting order removes it and emits
`Canceled{qty = open qty, reason = UserRequested}`. If `id` is not resting (never existed, already
fully traded, already canceled) the result is `Rejected{UnknownOrder}`; nothing else changes.
Cancel-after-fill is therefore an ordinary reject, not an error.

## 11. Replace

`Replace{id, new_price, new_qty}` acts on a **resting** order only.

**11.1 Semantics of `new_qty`.** It is the order's *new open (remaining) quantity*, not a new
total. Previously executed quantity is not tracked. `TODO(verify)`: BIST/OUCH replace may be
defined on total or leaves quantity; check the spec before mapping.

**11.2 Validation** (first failure → single `Rejected`, order untouched):
1. `id` not resting → `UnknownOrder`
2. `new_qty == 0` → `InvalidQuantity` (use Cancel)
3. `new_price` not acceptable (§2) → `InvalidPrice`

Then `Replaced{old_price, old_qty, price = new_price, qty = new_qty}` is emitted, and:

**11.3 Priority rule (explicit choice).** The order **keeps** its queue position iff
`new_price == old_price` **and** `new_qty <= old_qty` (a pure size reduction, or a no-op). In
that case the open quantity is updated in place and nothing else happens.

In every other case (price change, or quantity increase) the order **loses time priority**: it is
removed and re-enters as a fresh `Limit` order with the same id and participant, quantity
`new_qty` and price `new_price`. It first matches like any aggressor (§5, including §6). Any
remainder rests at the **back** of the queue at `new_price`. There is no second `Accepted` event
and no capacity or duplicate check (it already owns a slot and its id). Event order for a
re-entering order: `Replaced`, then any `Trade`s, then possibly `Canceled` (self-trade prevention).
If it trades completely, the order disappears.

## 12. Determinism

The engines are pure functions of the command stream and configuration: no wall clock, no
randomness, no iteration over hash-ordered containers, no pointer-dependent ordering. Tests
serialize event logs to a canonical little-endian byte format (`event_io.hpp`) and require
byte-identical output across runs, and a golden digest pins the output across platforms.

## 13. Not modeled (yet)

Trading sessions/auctions, order expiry, trade cancellation/bust, stop/iceberg/hidden orders,
per-participant risk limits, fees. Any BIST-specific behaviour is `TODO(verify)` until read from
the official documents.
