# Session 3 — Metaheuristic: MS-ELS, satellite kick, pheromone

This file feeds the "Method description" section of the report.

- **Code:**
  - [giant_tour.cpp](../solver/src/giant_tour.cpp): Concat and Mutate;
  - [split.cpp](../solver/src/split.cpp): Split;
  - [perturbation.cpp](../solver/src/perturbation.cpp): how daughters are built;
  - [satellite_sampler.cpp](../solver/src/satellite_sampler.cpp): uniform and
    pheromone samplers;
  - [meta.cpp](../solver/src/meta.cpp): the loop.
- **Tests:** [meta_tests.cpp](../solver/tests/meta_tests.cpp).
- **Results:** [experiment_log.md](experiment_log.md), Session 3 entry.

`--method meta` is the **default** (what the harness runs). It builds the greedy,
improves it with the Session 2 local search (VND), then runs the MS-ELS of Villegas et
al. (2010, §3.2) until the time budget runs out. `greedy` and `ls` remain available and
unchanged.

## 1. The idea in one paragraph

The VND stops at the first local optimum. To go further, the evolutionary local search
(ELS) repeatedly takes the current solution, the **mother**, and builds `nc`
**daughters** from it with a small random perturbation. It improves each daughter with
the VND and keeps the best one if it beats the mother. After `ni` generations, the
search **restarts** from a strong perturbation of the best solution found so far
(**multi-start**). The perturbation does not act on the routes directly. It acts on a
**giant tour**, the order in which all customers are visited, and **Split** rebuilds a
feasible solution from that order.

## 2. Components

### 2.1 Concat (solution → giant tour)

- **What it does.** It chains the customers of a solution into one permutation:
  satellites in main-tour order, the trips of each satellite in order, the customers
  of each trip in order.
- **Why.** It turns the solution into a representation where any perturbation stays
  feasible: a permutation can always be cut into valid trips.
- **What it loses and keeps.** It forgets where the trips are cut and which
  satellites serve them, and keeps the order.
- **Cost.** O(n).

### 2.2 Mutate (giant tour → giant tour)

- **What it does.** It exchanges `b` pairs of customers chosen uniformly at random
  (`i ≠ j`), with `b ≤ n/2`.
- **Why.** It is a small, controllable perturbation that never creates infeasibility,
  because it only changes the order.
- **Cost.** O(b).

### 2.3 Split (giant tour → solution)

**What it does.** A dynamic programme cuts the giant tour `T = (t1, …, tn)` into trips of
consecutive customers and gives each trip a satellite from an allowed set. It minimises
the trip costs plus the cost of chaining the satellites in the order of the trips
(depot → satellite of trip 1 → … → depot; two consecutive trips at the same satellite add
nothing).

```
F[l][j] = min over i < j with load(t_{i+1..j}) ≤ QV of  A[l][i] + y(i+1..j, l)
A[l][i] = d(depot, l) if i = 0,  else  min over k of F[k][i] + d(k, l)
y(i+1..j, l) = d(l, t_{i+1}) + Σ d(t_u, t_{u+1}) + d(t_j, l)
optimum = min over l of F[l][n] + d(l, depot)
```

- **Feasibility guaranteed.** Every demand is ≤ QV, so a one-customer trip always
  fits and every prefix of `T` can be served. Every customer of `T` lands in exactly
  one trip, and capacity is checked when the trips are formed.
- **Complexity.** O(n·p² + n·b·p), where `b` is the largest number of customers in
  one trip. `A[l][i]` is computed once per `(l, i)`. The paper's version scans every
  `(k, l)` pair for every trip and is O(n·b·p²); the optimum is the same, as the
  brute-force tests check.
- **Measured time.** At most 0.05 ms on the public instances, and 0.2 ms on a
  synthetic n = 200, p = 20 instance with ~50 customers per trip.
- **From the model to our `Solution`.** We group the trips by satellite and take the
  main tour from `main_tour(S)` (the cache of Session 2). This removes the paper's
  "weak splitting" (the same satellite visited twice in the chain) without its
  `EliminateWeakSplitting` step. The real cost `evaluate()` can therefore differ from
  the model cost; on the public instances they were always equal.
- **Measured on the `ls` optima.** `Split(Concat(ls))` was feasible and never worse
  on the 10 public instances. It was even better on 4 of them (−0.9 % to −3.0 %):
  Split re-cuts the trips and re-assigns their satellites optimally, which one-move
  local search cannot do.

### 2.4 The MS-ELS loop (`meta.cpp`)

```
mother = ls(greedy) = best;  b = 1
while time remains:
    repeat ni generations:
        T = Concat(mother)
        nc daughters: Mutate(T, b) → Split → VND        (one shared main-tour cache)
        best daughter < mother − ε → mother = it (after validate()), b = 1
        otherwise                  → b = min(b + 1, bmax)
    mother = VND(Split(Mutate(Concat(best), bpert)))     # multi-start restart
return best
```

**Parameters**, all from the paper (§4.3) and not tuned:

| Parameter | Value | What it controls |
|---|---:|---|
| `nc` | 5 | daughters per generation |
| `ni` | 10 | generations between two restarts |
| `b` / `bmax` | 1…4 | pairs exchanged per daughter: starts at 1, grows by 1 when a generation fails, resets to 1 when the mother improves (not at restarts, as in Algorithm 5) |
| `bpert` | 10 | pairs exchanged once at each restart, from the best solution: a strong jump |

- **Stop.** The search stops when the `Deadline` expires (28.5 s for a 30 s limit),
  checked before each daughter and inside the VND.
- **Comparison mode.** The development option `--max-daughters N` stops after `N`
  daughters instead, which makes a run reproducible for a given seed on any machine.
  With `N = 2500` this is exactly the paper's budget of VND calls
  (`nr·ni·nc = 50·10·5`).

### 2.5 Satellite kick (our contribution, `--perturb sat`)

In each generation, `m = 1` of the 5 daughters is a satellite kick instead of Mutate +
Split. Close and open are drawn with probability ½ each.

- **Close `s`** (when ≥ 2 satellites are open): Split the mother's giant tour with every
  satellite allowed except `s`. The trips of `s` are cut again and sent elsewhere.
- **Open `s'`** (a closed satellite that ≥ 2 customers would be closer to):
  1. compute `saving(c) = d(c, current satellite) − d(c, s')` and keep the customers
     with a positive saving;
  2. take a block of `k = max(3, round(f·n))` customers, `f` uniform in
     `[0.05, 0.10]`;
  3. draw the `k` customers among the `2k` largest savings, so the kick varies;
  4. chain the block by nearest neighbour from `s'`;
  5. put the block, contiguous, at the place of the giant tour that matches the
     cheapest insertion of `s'` in the main tour;
  6. Split with the mother's satellites plus `s'`.

  If Split does not use `s'`, the kick is **null** and another `s'` is drawn (at most
  3 attempts). If no kick is possible, that daughter is built by the paper's
  perturbation instead.
- **Why a block.** A single customer moved to `s'` would be sent back by the VND at
  once: returning it closes `s'` and saves the whole detour of the main tour. The
  kick has to open `s'` with enough load to pay for itself.
- **Why `f` is a fraction of `n`.** A fixed block size would be huge for n = 25 and
  negligible for n = 200.
- **Separate random stream.** The kick uses its own random stream, so with `m = 0` the
  run is exactly the paper's (this is tested).
- **Counters.** Each kind (close, open) counts how many kicks were tried, were null,
  were reverted by the VND, and were accepted as the new mother.

### 2.6 Satellite samplers (`--sampler uniform|pheromone`)

The kick asks a sampler which satellite to close or open.

- **`uniform`.** Every candidate is equally likely. This is the baseline of the kick.
- **`pheromone`.** An ACO-style memory, with the MAX-MIN Ant System bounds:
  - one `τ_s ∈ [τ_min, τ_max] = [0.05, 1]` per satellite, starting at `τ_max` and
    **kept across restarts** (memory the multi-start alone does not have);
  - after each generation: `τ_s ← (1 − ρ)·τ_s + ρ·[s used by the mother]`, with
    `ρ = 0.1`;
  - **open** with weight `τ_s^α · η_s^β`, where `η_s` is the sum of the positive
    savings;
  - **close** with weight `(1/τ_s)^α · (1/n_s)^β`, where `n_s` is the number of
    customers served;
  - `α = β = 1`.

  This is **not a full ACO**: no ant builds a solution. It is a pheromone memory
  that guides the kick, and Split + VND play the role of the construction.
- **A caveat on closing.** Open satellites usually all have a high `τ`, so when
  closing, the heuristic part weighs more than the pheromone; the memory matters
  mostly when opening.

## 3. Why the solution is always feasible, and never worse than `ls`

- Every daughter comes out of Split, so it is feasible by construction. The VND keeps
  it feasible (Session 2 invariants).
- Every solution that becomes a mother passes `validate()`. The returned solution is
  the best mother seen, and the first mother is `ls(greedy)`, so
  **cost(meta) ≤ cost(ls)** in every run.
- Before writing, `main` validates again. If anything failed, it would write the `ls`
  solution (`status=ls_fallback`). This never happened in the 390 recorded
  metaheuristic runs (300 in comparison mode, 90 in performance mode).
- **Time safety.**
  - The search stops at 28.5 s.
  - Validation and writing take milliseconds of the 1.5 s margin; the worst
    measured overshoot was 4.6 ms, and the worst harness time 28.565 s.
  - On a slower machine the method simply makes fewer daughters.
  - The main-tour cache is cleared if it exceeds 200 000 sets. This bounds memory and
    never changes a result.

## 4. Differences from the paper

| Paper (Villegas et al. 2010) | Ours | Why |
|---|---|---|
| first mother: VND(Split(nearest-neighbour giant tour)) | `ls(greedy)` | guarantees the result is never worse than our submitted Session 2 method |
| VND with 5 neighbourhoods (relocate and swap, also on satellites; 2-opt\*; close; open) | our Session 2 VND with 3 (intra-trip 2-opt, relocate, satellite change of a trip) | scope fixed in Session 2; cheaper per call but weaker |
| `EliminateWeakSplitting` | trips grouped by satellite + `main_tour(S)` from the cache | simpler; the main tour is re-optimised anyway |
| stop after 2500 VND calls | stop by time (28.5 s); 2500 daughters only in comparison mode | the course's rule is 30 s of wall-clock time |
| Split in O(n·b·p²) | same optimum in O(n·p² + n·b·p) | `A[l][i]` computed once |

## 5. Experimental protocol and outcome (summary)

There are two modes; the details are in `experiment_log.md`.

**Comparison mode** (`results/session3_budget/`): 2500 VND calls per run, seeds 0–9,
deterministic.

- Our paper variant averages **0.63 %** above the BKS, against 0.29 % for the
  paper's MS-ELS. Our VND is weaker per call, but each call takes 0.01–0.9 ms, against
  roughly 0.13 s in the paper (Java, 2010 hardware).
- The kick (uniform: 0.57 %) and the kick with pheromone (0.57 %) are not
  significantly better: sign tests, p = 0.146 and 0.180.

**Performance mode** (`results/session3_meta/`): 30 s, seeds 0, 1, 2.

- Paper variant **0.14 %** (BKS reached in 20 of 30 runs), uniform kick 0.16 %,
  pheromone kick 0.17 %.
- There is no significant difference, and no contradiction with the choice made in
  comparison mode.

**Decision rule (fixed before the runs).** We use the paired sign test, as the paper
does in §4.3. A more complex variant replaces a simpler one only with a one-sided
p < 0.05. **Result: the default is the paper's MS-ELS** (`--perturb paper`).

**The kick is a negative result, analysed.**

- *For the mechanism:* a kick daughter becomes the new mother 10 % of the time,
  against 7.1 % for a paper daughter, and the kick variants are ahead after 0.1 s.
- *Against a measurable gain:*
  - about 60 % of open kicks are null;
  - 35–41 % of the remaining open kicks and 50–59 % of the close kicks are undone by
    the VND;
  - the paper's perturbation alone already reaches the BKS on 6–8 of the 10
    instances, so little room is left.

## 6. Decisions to defend (one sentence each)

- **MS-ELS, not GRASP or plain ILS.** It reuses our VND directly, and in the paper
  MS-ELS and MS-ILS are the most accurate methods and much faster than GRASP/VND.
- **Split as the perturbation engine.** Any change of order stays feasible, and Split
  re-optimises trip cuts and satellites, which our one-move VND cannot do.
- **One perturbation per daughter, never both.** Each daughter tests one mechanism, so
  the counters can tell which one helped.
- **A pull block to open a satellite.** A one-customer trip at a new satellite would be
  undone at once by best-improvement VND, because returning it saves the whole detour.
- **Block size as a fraction of n.** The same relative strength from n = 25 to
  n = 200.
- **Pheromone only as a sampler.** A small, explainable memory across restarts,
  instead of a full ACO that would replace the method.
- **Paper parameters kept.** Nothing was tuned, so nothing could be over-fitted to the
  public instances.
- **Two modes, and the decision in comparison mode.** Equal VND calls give a fair
  comparison with the paper, with 10 deterministic seeds and no ceiling effect; the
  30 s mode is what we submit, and it only confirms.
- **Decision rule fixed before running.** It prevents choosing the variant after
  seeing which one "looks" best.

## 7. Questions the professor may ask

**How do you escape local optima?** We perturb the current local optimum (exchange a few
customers in its giant tour, or close or open a satellite), rebuild a solution with
Split, and run the VND again. A better result replaces the current solution; when nothing
improves for ten generations, we restart from a strong perturbation of the best
solution.

**What is the difference between ILS and ELS?** ILS builds one perturbed solution per
iteration and keeps it if it is better. ELS builds several daughters from the same
mother (5 here) and keeps the best of them if it beats the mother, so it explores more
around each local optimum.

**What does Split do, and why does it guarantee feasibility?** It cuts a customer order
into trips of consecutive customers and chooses each trip's satellite, optimally, by
dynamic programming. It only creates trips that fit in the truck, and a one-customer
trip always fits, so a feasible split always exists and every customer is served once.

**What are Concat and Mutate, and in which order do they run?** Concat turns the mother
into a giant tour (all customers in visiting order). Mutate exchanges `b` pairs of
customers in it. Split then rebuilds a solution, and the VND improves it:
Concat → Mutate → Split → VND.

**How do you guarantee that `meta` is never worse than `ls`?** The first mother is the
`ls` solution, and we only ever return the best mother seen, which is validated. So the
result can only be equal or better.

**What does each parameter control?** `nc` is the number of daughters per generation.
`ni` is the number of generations before a restart. `b` is the number of pairs swapped
per daughter (1 to `bmax = 4`, growing while nothing improves). `bpert` is the number of
pairs swapped once at a restart, from the best solution.

**Why perturb satellites?** Our VND moves one customer or one trip at a time, so it cannot
open a satellite that only pays off when several customers from different trips are
gathered there. The kick does that in one step.

**How does the pheromone work, and what is ACO?** In ant colony optimisation, ants build
solutions guided by pheromone left on good choices, which evaporates over time. We keep
only that memory: each satellite has a pheromone value that grows when good solutions
use it and evaporates otherwise, and it biases which satellite the kick opens or closes.

**What did not work?** The satellite kick and the pheromone did not improve the final cost
significantly. About 60 % of the open kicks are rejected by Split, many kicks are undone
by the VND, and the paper's method alone already reaches the best-known solution on most
instances. The kick does help early in the search, and its daughters are more often
accepted.

**What was each member's contribution?** *(To be completed by the team; see
`docs/ai_usage_log.md`.)*

## 8. Limitations

- `m = 1`, the block fraction and the pheromone parameters were fixed a priori and
  never tuned.
- The decision rests on the 10 public instances (3 seeds in performance mode).
- With equal VND calls our MS-ELS is behind the paper's (weaker VND); with 30 s it
  compensates by making far more calls (32 000 to 2 million per run).
- A much slower evaluation machine would make fewer calls. The comparison mode
  (2500 calls, where we are at 0.63 %) shows the quality to expect at that end.
