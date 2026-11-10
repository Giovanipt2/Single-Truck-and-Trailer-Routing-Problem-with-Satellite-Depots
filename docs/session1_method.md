# Session 1 — Greedy constructor (cluster-first, route-second)

This file feeds the "Method description" section of the report. Code:
[solver/src/greedy.cpp](../solver/src/greedy.cpp).

## 1. Representation

A solution is stored directly as routes. This makes validation simple:

- **main tour**: ordered list of distinct satellites `(s1, …, sk)`. The depot is implicit
  at both ends, so the route is `0 → s1 → … → sk → 0`;
- **trips**: list of `{satellite, customers}`. A trip is
  `satellite → c1 → … → cm → satellite`; the root satellite is implicit at both ends.

Inside the solver every node has a **dense index**: depot `0`, satellites `1..p`,
customers `p+1..p+n`. Within each category the indices follow the **original ids in
increasing order**, so "smallest dense index" always means "smallest id". The solution
is written with the original ids. Distances are precomputed once into an `N×N` matrix
(Euclidean, not rounded).

Objective (recomputed from scratch by `evaluate()`, which is the source of truth):

```
f = Σ main-tour arcs + Σ over trips (satellite→c1 + Σ ci→ci+1 + cm→satellite)
```

## 2. The three greedy rules

QV is the truck capacity and `tol = 1e-9·max(1, QV)` is the scorer's tolerance.

```
GREEDY(instance):
  # Step 1 — clustering
  for each customer c:
      U[ argmin_s d(c, s) ] ← U[...] ∪ {c}          # ties: smallest satellite id

  # Step 2 — trips of each satellite (satellites in increasing id)
  trips ← []
  for each satellite s with U[s] ≠ ∅:
      while some customer of U[s] is unserved:
          pos ← s ; load ← 0 ; trip ← []
          loop:
              F ← { c ∈ U[s] unserved : load + q_c ≤ QV + tol }
              if F = ∅: break                       # nobody fits: close the trip
              c* ← argmin_{c ∈ F} d(pos, c)          # ties: smallest customer id
              append c* to trip ; load += q_c* ; pos ← c* ; mark c* served
          trips.append( (s, trip) )

  # Step 3 — main tour over the open satellites
  open ← { s : U[s] ≠ ∅ }                           # = satellites that received trips
  pos ← depot ; tour ← []
  while open ≠ ∅:
      s* ← argmin_{s ∈ open} d(pos, s)              # ties: smallest satellite id
      tour.append(s*) ; open ← open \ {s*} ; pos ← s*
  return (tour, trips)                              # the tour closes back at the depot
```

The method is deterministic. `--seed` is accepted and written to the metadata, but this
method draws no random number.

## 3. Why the result is always feasible (invariants)

1. **Each customer is in exactly one trip.** Step 1 puts each customer in exactly one
   cluster `U[s]`, so the clusters partition the customers. In step 2 a customer is
   added only if it is still unserved, and it is marked served right away. The `while`
   loop runs until every customer of `U[s]` is served.
2. **Each trip respects the capacity.** A customer is added only after checking
   `load + q ≤ QV + tol`, the same test the scorer uses.
3. **Step 2 always terminates and no trip is empty.** The instance loader checks
   `q_c ≤ QV` for every customer. An empty truck (load 0) can therefore always take some
   unserved customer, so every trip gets at least one.
4. **Every trip's root is on the main tour.** The tour visits exactly the satellites
   that received trips.
5. **The tour visits each satellite at most once.** A satellite is removed from `open`
   when it is visited.

The program also checks these properties independently before writing. `validate()`
reproduces the official scorer's rules and `evaluate()` recomputes the full cost. If
validation ever failed, the solver would write a trivially feasible fallback instead:
one trip per customer at its nearest satellite, with a nearest-neighbour main tour.
That fallback is validated too.

## 4. Complexity

With `N = 1 + p + n` nodes and `m_s = |U[s]|`:

- preprocessing: distance matrix `O(N²)`, satellites sorted per customer `O(n·p log p)`;
- step 1: `O(n)` (the nearest satellite is precomputed);
- step 2: each insertion scans the cluster, so `O(Σ_s m_s²) ≤ O(n²)`;
- step 3: `O(k²)` for `k ≤ p` open satellites.

In practice one run takes under 10 ms on the largest public instance (n = 200),
including process start-up and I/O.

## 5. Known limitation (expected, not fixed in Session 1)

Step 1 assigns customers **without looking at the main-tour cost**. A satellite is
opened as soon as it is the nearest one for a single customer. The greedy therefore
tends to open many satellites: 9 of 10 on STTRP-25-10-1-rd, 18 of 20 on the 100-20
instances. Each one adds main-tour travel. This is why the professor's single-satellite
"Reference nearest" beats it on STTRP-25-10-1-rd (786.39 vs 872.96) and, by a small
margin, on STTRP-25-5-2-rd (717.09 vs 719.38).

A second source of extra cost is that trips are filled by nearest neighbour. That rule
neither balances loads nor optimises trip order. The paper's CFRS uses an insertion
heuristic instead, and our results are 4–18% above its values.

## 6. What the constructor fixes vs. what the search may explore later

| Decision | Fixed by the greedy | Can be explored in Session 2/3 |
|---|---|---|
| which satellites are open | all nearest satellites | open/close satellite moves (main target) |
| customer → satellite assignment | nearest satellite | relocate a customer/trip to another satellite |
| customer → trip partition | nearest-neighbour filling until full | relocate / swap between trips, merge/split trips |
| order inside a trip | nearest-neighbour order | 2-opt, or-opt within a trip |
| main-tour order | nearest neighbour from the depot | 2-opt on the main tour |

Extension points already present in the code: `Deadline` (time budget minus a safety
margin), `Rng` (portable SplitMix64 seeded by `--seed`), `--method` dispatch in `main.cpp`,
and comments in `instance.hpp` marking where neighbour lists and a main-tour cost cache
will go.
