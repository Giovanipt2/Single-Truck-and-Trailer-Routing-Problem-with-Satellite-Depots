# Session 2 — Local search (variable neighbourhood descent)

This file feeds the "Method description" section of the report. Code:
[solver/src/local_search.cpp](../solver/src/local_search.cpp) (moves and descent) and
[solver/src/main_tour.cpp](../solver/src/main_tour.cpp) (main tour). Tests:
[solver/tests/local_search_tests.cpp](../solver/tests/local_search_tests.cpp).

`--method ls` (the default, so it is what the harness runs) builds the Session 1
greedy solution and then improves it. `--method greedy` still gives exactly the
Session 1 solution.

## 1. Notation

- A **trip** `T` has a satellite `s` and customers `c1 … ck`. Its closed route is
  `r = [s, c1, …, ck, s]`, so `r[0] = r[k+1] = s` and `r[i] = ci`.
- `d(a, b)` is the (symmetric) distance and `q_c` the demand of customer `c`.
- `load(T)` is the sum of the demands of `T`.
- `QV` is the truck capacity, and `tol = 1e-9·max(1, QV)` is the scorer's tolerance.
- `S` is the set of satellites that have **at least one trip**.
- `main_cost(S)` is the cost of the main tour through `S` (section 3).
- Objective: `f = main_cost(S) + Σ trip costs`.

## 2. The three neighbourhoods

A **move** is a small change of the current solution. Its **delta** `δ` is the change in
total cost. We compute `δ` from **only the arcs that change** (O(1) per move), instead of
recomputing the whole objective (O(n)).

### 2.1 2-opt inside a trip

**What it does.** Reverse the segment `ci … cj` of one trip, for `1 ≤ i < j ≤ k`.

| Removed arcs | Added arcs |
|---|---|
| `(r[i-1], r[i])`, `(r[j], r[j+1])` | `(r[i-1], r[j])`, `(r[i], r[j+1])` |

```
δ = d(r[i-1], r[j]) + d(r[i], r[j+1]) − d(r[i-1], r[i]) − d(r[j], r[j+1])
```

- The arcs inside the reversed segment are travelled backwards but keep their length,
  because distances are symmetric. Euclidean distances always are; for `explicit`
  matrices the instance loader now rejects asymmetric ones, exactly like the official
  scorer.
- `(i, j) = (1, k)` (reversing the whole trip) gives `δ = 0` and is skipped.
- **Capacity / coverage.** Unchanged: the same customers stay in the same trip, so
  there is nothing to check.
- **Size.** O(k²) moves per trip.

### 2.2 Relocate

**What it does.** Take customer `c` out of trip `A` (neighbours `p` and `n` in `A`) and
insert it between two consecutive nodes `(u, v)` of a trip `B`. `B` may be `A` itself
(the customer changes position inside its trip) or another existing trip.

| Removed arcs | Added arcs |
|---|---|
| `(p, c)`, `(c, n)`, `(u, v)` | `(p, n)`, `(u, c)`, `(c, v)` |

```
δ = [d(u,c) + d(c,v) − d(u,v)] − [d(p,c) + d(c,n) − d(p,n)]   (+ main-tour term, below)
```

- **B = A.** `(u, v)` is taken from the route of `A` *without* `c`, and the
  reinsertion at its own place `(u, v) = (p, n)` is skipped.
- **A becomes empty.** If `c` was alone in `A`, then `p = n = s_A`, and since
  `d(s, s) = 0` the removal part is `2·d(s_A, c)`. The empty trip is deleted.
- **Satellite closes.** If, in addition, `A` was the last trip of `s_A`, then `s_A`
  leaves `S` and the delta gains `main_cost(S ∖ {s_A}) − main_cost(S)`. If `s_A` still
  has another trip, there is no main-tour term.
- **Capacity.** If `B ≠ A`, the move is only considered when
  `load(B) + q_c ≤ QV + tol`. The check happens **before** the delta is computed. The
  origin trip only loses load, and `B = A` keeps the same load.
- **Coverage.** Preserved by construction: the customer leaves one place and enters
  exactly one other place.
- **Size.** O(n·(n + #trips)) moves.

### 2.3 Satellite change of a trip ("resat")

**What it does.** Trip `T` (satellite `s`) leaves from another satellite `s' ≠ s`
instead, keeping the order of its customers. `s'` can be a satellite that is already in
`S` or a closed one (which this opens).

| Removed arcs | Added arcs |
|---|---|
| `(s, c1)`, `(ck, s)` | `(s', c1)`, `(ck, s')` |

```
δ = d(s',c1) + d(ck,s') − d(s,c1) − d(ck,s) + main_cost(S') − main_cost(S)
```

- `S'` is `S` without `s` (if `T` was its last trip) and with `s'` (if `s'` was not
  in `S`).
- The inside of the trip does not change, and 2-opt can reorder it afterwards.
- **Capacity / coverage.** Unchanged: same customers, same load. An `assert` checks
  that `s'` is in `S'`.
- **Size.** O(#trips·p) moves.

This neighbourhood is what lets the search **close and open satellites**. That was the
main weakness of the greedy (Session 1 analysis); relocate can also close a satellite
by emptying its last trip.

## 3. The main tour: a function of S, with a cache

The main tour is **not** a neighbourhood. Once `S` is known, the main tour is rebuilt by
a small deterministic heuristic, `main_tour(S)`:

1. nearest neighbour from the depot (exactly the Session 1 rule, ties by smallest id);
2. best-improvement descent on the closed tour `depot → … → depot` with 2-opt (reverse
   a segment of satellites) and or-opt (move one satellite), until nothing improves by
   more than `1e-9·max(1, cost)`.

The result (order **and** cost) is **cached per set `S`**. Moves that change `S` ask
for the same sets again and again, and with the cache each set is computed once.

- **Key.** The cache is a `std::map` keyed by the sorted list of satellites. It needs
  no hash function and puts no limit on `p`.
- **Before the descent.** The greedy's main tour is replaced by `main_tour(S)`. This
  can only lower its cost, because the heuristic starts from the greedy's own
  nearest-neighbour tour.
- **Always in sync.** The written main tour is always exactly the `order` that
  produced the `main_cost(S)` used in the deltas. The tracked cost and `evaluate()`
  therefore describe the same solution.
- **Quality.** We compared it with the optimum obtained by enumerating every order, on
  1065 random sets of 1 to 8 satellites taken from the public instances (unit test
  `test_main_tour_quality_against_enumeration`). It found the optimum in **1065/1065**
  sets. For larger sets (up to 17 open satellites on the 100-20 instances) the optimum
  is not known, and the heuristic gives no guarantee.

With `--ops` without `main` (ablation only), `main_tour(S)` is the nearest-neighbour
tour without the descent.

## 4. Improvement rule and the descent (VND)

```
sol ← greedy();  sol.main_tour ← main_tour(S)
loop:
    for N in [2-opt, relocate, resat]:            # fixed order
        m ← best move of N (smallest δ; ties: first found)
        if δ(m) < −ε: apply m; restart the loop at 2-opt
    if no neighbourhood applied a move: stop ("local optimum")
    if the deadline expired: stop ("deadline")
ε = 1e-9 · max(1, current cost)
```

- **Best improvement.** In each neighbourhood we evaluate every move and apply the
  best one, only if it improves by more than `ε`.
- **Variable neighbourhood descent.** We move to the next neighbourhood only when the
  current one has no improving move. After any improvement we go back to the first,
  cheapest one.
- **Order.** 2-opt (cheapest scan, only reorders) → relocate (moves customers, can
  close a satellite) → resat (most expensive, changes the satellites).
- **Deadline.** It is checked inside every scan, once per trip or customer. An
  interrupted scan returns no move, so the current, always feasible solution is
  written.

### Feasibility invariants (why the solution stays feasible)

- Every customer is in exactly one trip: moves only reorder customers or move one
  customer from one place to exactly one other place.
- Every trip has load ≤ `QV + tol`: only a relocate to another trip adds load, and it
  is checked first.
- No trip is empty: a trip emptied by relocate is deleted.
- The main tour visits exactly the satellites that have trips, each once: it is always
  `main_tour(S)`, recomputed whenever `S` changes. `S` is never empty, because a
  customer always lands in some trip.

### Safety net

Before writing, the solver runs `validate()` (the same rules as the official scorer). It
also compares the tracked cost (the sum of the applied deltas) with `evaluate()` (full
recomputation, the source of truth). If the solution is infeasible or the two costs
differ by more than `1e-6` relative, it prints a warning and writes the greedy solution
instead (`status=greedy_fallback`). This never happened in the tests or the benchmarks.

## 5. How we know the deltas are right

The statement asks to "use incremental cost evaluation only after comparing it with
complete rescoring on small examples". The unit tests do exactly that:

- **Delta property test.**
  - 60 random instances (1–6 satellites, 1–15 customers, real coordinates and
    demands, non-contiguous ids in shuffled order) and random feasible starting
    solutions.
  - 813 2-opt, 481 relocate and 971 satellite-change moves.
  - For each move, `δ` must equal `evaluate(after) − evaluate(before)` within `1e-9`
    relative. `after` is built by **independent** test code: copy the solution, edit
    it, rebuild the main tour.
  - Half of the moves are also applied, and the resulting state must match the
    independent neighbour exactly. The 410 relocations rejected by the capacity check
    were confirmed infeasible by `validate()`.
- **Edge cases.**
  - 2-opt on trips of 1, 2 and 3 customers.
  - Relocate exactly to `QV` (accepted) and one unit above (rejected); inside the same
    trip; emptying a trip whose satellite keeps another trip; emptying the last trip
    of a satellite (closes it, delta includes the main-tour term).
  - Satellite change that opens a new satellite, that closes the origin, and towards a
    satellite already on the tour.
- **Local optimum by brute force.**
  - On 40 random instances, after the descent, every neighbour of the three
    neighbourhoods is built explicitly and fully evaluated.
  - None is better than the result by more than `ε`.
  - The cost decreases strictly along the run, and a second run gives the same
    solution.
- **End to end.** On the public instances, the solver's tracked cost equals the official
  scorer's cost within `2·10⁻¹⁶` relative.

## 6. Decisions to defend (one sentence each)

- **Best improvement.**
  - It is deterministic and does not depend on the scan order.
  - The paper's preliminary experiment (Table 4) found best improvement 3–4.6 % better
    than first improvement, and also faster, for its VND. The variant the paper
    retained, VND4, uses five neighbourhoods: three for routing and two for choosing
    trailer points.
- **VND with a fixed order.** The cheap neighbourhood that only reorders is tried
  first. The ones that move customers or satellites come after, so the expensive scans
  run only when the cheap ones are exhausted.
- **Main tour recomputed by a heuristic, with a cache.** The tour depends only on `S`,
  so treating it as a function of `S` keeps the moves simple. It is optimal on every
  tested set of up to 8 satellites, and the cache makes repeated sets free.
- **Incremental delta verified against `evaluate()`.** This is what makes the descent
  fast (O(1) per move), and the property tests plus the final check show it is exact.
- **Swap left out.** It was cut for time and scope. A Python prototype made during
  planning (in the chat, **not** checked in the C++ solver) suggested a negligible
  gain over the other neighbourhoods.
- **Seeds have no effect.** The greedy and the descent are deterministic, so seeds 0, 1
  and 2 give the same solution. The seed is still read and written to `metadata`, so
  the Session 3 pipeline will be identical.

## 7. Known limitations

- **It stops at the first local optimum.** On the public instances that takes 3–13 ms,
  so more than 99.9 % of the 30-second budget is unused.
- **Relocating one customer at a time cannot merge trips** when every intermediate step
  is worse. The clearest case is `STTRP-25-5-2-rd` (QV = 2000): the search ends with
  the same routes as on `STTRP-25-5-1-rd` (QV = 1000), with two trips travelled in
  the opposite direction. That costs 584.03, the BKS of the QV = 1000 instance, but
  the QV = 2000 BKS is 508.48.
- **The result depends on the starting point.** `STTRP-50-10-2-c` (QV = 2000) ends at
  405.61, worse than the 396.63 reached on `STTRP-50-10-1-c` (QV = 1000), although
  that solution is also feasible with the larger truck.
- **Too many satellites stay open on the random instances** with many satellites:
  16–17 of 20 on the 100-20 instances.
- **The main-tour heuristic is not exact** for large sets of satellites.

## 8. Questions the professor may ask

**What is a neighbourhood?** The set of solutions reachable from the current one by one
small change of a given kind. For relocate, for example, it is every way of moving one
customer to another position. The local search looks at a neighbourhood, picks a better
neighbour, and repeats.

**Why stop at a local optimum?** A descent only accepts improvements. When no neighbour
in any of the three neighbourhoods is better, there is nothing left to accept. The
solution is optimal *with respect to these moves*, not necessarily globally.

**Why best improvement and not first improvement?** Best improvement does not depend on
the order in which moves are scanned, so the result is reproducible and easy to explain.
The paper also measured it as better and faster in its VND. Our scans take milliseconds,
so evaluating every move costs nothing noticeable.

**Why does 2-opt not need a capacity check?** It only changes the order of the
customers inside one trip. The same customers stay in the same trip, so the load does
not change.

**Which distance terms change in a relocate?** Three arcs are removed, `(p,c)`, `(c,n)`
and `(u,v)`, and three are added, `(p,n)`, `(u,c)` and `(c,v)`. If this empties the
last trip of a satellite, the main-tour cost changes too.

**What happens when a trip becomes empty?** It is deleted. If it was the last trip of
its satellite, the satellite leaves the main tour, which is recomputed for the new set
of satellites. That cost change is already included in the move's delta.

**Why is the main tour not a neighbourhood?** Given the set of satellites with trips,
the best main tour is a separate small problem (a TSP on at most `p` points). We solve
it with a heuristic and cache it, so every move sees the main-tour cost of the
satellites it would leave open. This keeps the three moves simple.

**How do you know the delta is right?** For thousands of random moves on random
instances, the delta equals the difference of two full recomputations by `evaluate()`.
On the public instances, the cost tracked by summing deltas equals the official scorer's
cost to about `10⁻¹⁶`.

**What does greedy + local search still not solve, and how will Session 3 help?** The
search stops at the first local optimum. It cannot accept a worse intermediate step,
for example to merge two trips or to move several customers together. A metaheuristic
uses the remaining 30-second budget to leave local optima, by perturbing the solution
or restarting from different solutions, and keeps the best result.
