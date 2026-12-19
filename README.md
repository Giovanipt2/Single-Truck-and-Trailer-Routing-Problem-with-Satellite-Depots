<div align="center">

# Single Truck and Trailer Routing with Satellite Depots

**Greedy construction, local search and a metaheuristic for the STTRPSD**

Group 1 — Metaheuristics course project, IMT Mines Alès (2026)

![C++17](https://img.shields.io/badge/solver-C%2B%2B17-00599C)
![no dependencies](https://img.shields.io/badge/solver%20dependencies-none-2ea44f)
![Python 3.10+](https://img.shields.io/badge/tools-Python%203.10%2B-3776AB)
![status](https://img.shields.io/badge/status-3%20of%203%20sessions-2ea44f)

</div>

---

## Table of contents

1. [Overview](#1-overview)
2. [The problem](#2-the-problem)
   - [Intuition](#21-intuition)
   - [Formal model](#22-formal-model)
   - [Details that matter](#23-details-that-matter)
   - [Benchmark instances](#24-benchmark-instances)
3. [Project rules that drive the design](#3-project-rules-that-drive-the-design)
4. [Our approaches](#4-our-approaches)
   - [4.1 Greedy constructor (Session 1)](#41-greedy-constructor-session-1)
   - [4.2 Local search (Session 2)](#42-local-search-session-2)
   - [4.3 Metaheuristic (Session 3)](#43-metaheuristic-session-3)
5. [Repository structure](#5-repository-structure)
6. [Getting started](#6-getting-started)
7. [Running experiments](#7-running-experiments)
8. [Results](#8-results)
9. [How the code works](#9-how-the-code-works)
10. [Team and use of generative AI](#10-team-and-use-of-generative-ai)
11. [References](#11-references)

---

## 1. Overview

This repository contains our solver for the **Single Truck and Trailer Routing Problem
with Satellite Depots** (STTRPSD; Villegas et al., 2010). It is built in three stages, and
each stage stays available so that its contribution can be measured:

| Stage | Method (`--method`) | Status | Average gap to best known |
|---|---|---|---|
| Session 1 — greedy constructor | `greedy` | ✅ done | +37.0 % |
| Session 2 — greedy + local search | `ls` | ✅ done | +7.5 % |
| Session 3 — metaheuristic (MS-ELS of the paper, 30 s) | `meta` (**default**, submitted) | ✅ done | +0.14 % |

The submitted method runs the greedy, the local search, and then the multi-start
evolutionary local search of Villegas et al. (2010) for the whole 30 s budget. It reaches
the best-known solution on 6 of the 10 public instances in every run.

The method, the experimental protocol and the analysis are described in the **report**:
[`report/main.pdf`](report/main.pdf) (LaTeX sources in [`report/`](report/)).
[`SUBMISSION.md`](SUBMISSION.md) lists where each item requested by the statement is.

The **solver** is a single C++17 executable with no external dependency. It follows the
course's solver interface and writes solutions in the official JSON format. All
evaluations use the **professor's independent scorer and benchmark harness**, included
as a git submodule. **Python** is used only for tooling: the experiment pipeline uses
the standard library only, and the report figures use a small virtual environment.

## 2. The problem

### 2.1 Intuition

A single truck pulling a detachable trailer leaves a main depot to serve customers. The
**customers are reachable by the truck alone** (for example, narrow farm roads in milk
collection). The vehicle therefore drives with its trailer to a few **satellite depots**,
parks the trailer there, and makes one or more **truck-only trips** from that satellite.
Each trip visits some customers and returns to the same satellite. The vehicle then picks
up the trailer, continues to the next satellite, and finally returns to the depot.

<p align="center">
  <img src="docs/figures/toy_solution.png" width="560" alt="Toy instance solution">
</p>

*The course's toy instance: the main tour 0 → 1 → 2 → 0 (thick line) and three truck trips:
(1; 3, 4), (2; 5) and (2; 6). With capacity QV = 10, customers 5 (q = 8) and 6 (q = 7)
cannot share a trip. Total cost = 16 + 25.5498… = **41.5498…***

The decisions are: **which satellites to use and in what order** (main tour), **which
customers go to which satellite and trip**, and **the visiting order inside each trip**.
The goal is to minimise the **total distance travelled**.

### 2.2 Formal model

Let `0` be the main depot, `S` the satellites and `C` the customers, with demands
`q_i > 0`, truck capacity `QV` and trailer capacity `QT`. Distances `d_ij` are
Euclidean and **not rounded**.

A solution consists of:

- a **main tour** `M = (0, s_1, …, s_k, 0)` with `k ≥ 1` *distinct* satellites;
- a set of **truck trips** `R`. Each trip `r` has a root satellite `s(r)` and a
  nonempty customer sequence. It is executed as `s(r) → i_1 → … → i_m → s(r)`.

It is **feasible** when:

1. the root of every trip is on the main tour;
2. every customer is in exactly one trip, exactly once;
3. every trip carries at most `QV`: `Σ q_i ≤ QV`;
4. the main tour visits only the depot and satellites, and trips visit only customers.

The objective is

```
minimise  f = Σ main-tour arcs  +  Σ_trips ( d(s, i_1) + Σ d(i_h, i_h+1) + d(i_m, s) )
```

### 2.3 Details that matter

- **Capacity is checked per truck trip.** A satellite may serve far more than `QV` in
  total, because the truck returns to reload. `QT` only appears in the instance condition
  `Σ q_i ≤ QV + QT`.
- **Satellites have no capacity, no opening cost and no trip limit.** Several trips may
  start from the same satellite.
- **Return legs are always charged**, including for a single-customer trip (`2·d`) and for
  a main tour with one satellite.
- A satellite visited with no trip is **allowed but charged**. Removing it never increases
  the cost.
- Distances are **unrounded Euclidean**. Capacity comparisons use the scorer's tolerance
  `1e-9·max(1, QV)`.
- The real trade-off: **each extra satellite adds main-tour distance but shortens the
  trips**. A good solution balances the two levels.

### 2.4 Benchmark instances

The instances come from the 32-instance benchmark of Villegas et al. (2010), with
`n ∈ {25, 50, 100, 200}` customers, `p ∈ {5, 10, 20}` satellites, `QV ∈ {1000, 2000}` and
two layouts: clustered (`c`) or random (`rd`). Names follow `STTRP-n-p-QV/1000-type`.
We received **10 public instances**. The assessment uses **10 hidden instances with similar
characteristics**, so the solver must be general.

| Public instance | Paper # | n | p | QV | Best known (BKS) |
|---|---:|---:|---:|---:|---:|
| STTRP-25-5-1-rd | 3 | 25 | 5 | 1000 | 584.03 |
| STTRP-25-5-2-rd | 4 | 25 | 5 | 2000 | 508.48 |
| STTRP-25-10-1-rd | 7 | 25 | 10 | 1000 | 573.96 |
| STTRP-50-5-2-c | 10 | 50 | 5 | 2000 | 516.98 |
| STTRP-50-10-1-c | 13 | 50 | 10 | 1000 | 387.83 |
| STTRP-50-10-2-c | 14 | 50 | 10 | 2000 | 367.01 |
| STTRP-100-20-1-rd | 23 | 100 | 20 | 1000 | 1143.10 |
| STTRP-100-20-2-rd | 24 | 100 | 20 | 2000 | 1060.75 |
| STTRP-200-10-1-c | 25 | 200 | 10 | 1000 | 822.52 |
| STTRP-200-10-2-c | 26 | 200 | 10 | 2000 | 714.33 |

BKS values come from the paper's Table 5 and are stored in
[`results/reference/bks_villegas2010.csv`](results/reference/bks_villegas2010.csv), which
is used only for reporting.

## 3. Project rules that drive the design

| Rule | Consequence in our code |
|---|---|
| Interface: `--instance --solution --seed --time-limit`, no shell, compiled programs allowed | `bin/sttrpsd_solver` parses exactly these flags. `--method` is optional and its default is the method we submit |
| **30 s wall-clock per run, including start-up**; one CPU; no threads, network or prompt | `Deadline` = limit − safety margin, measured from the first line of `main`; single-threaded |
| A timeout, crash, nonzero exit, malformed or infeasible output **scores 0** | independent `validate()` before writing, safe fallback solution, atomic file write, exit code 0 |
| The solution JSON accepts **only** the schema fields (no `cost` field) | exact schema output; cost and time go to stderr |
| Seeds **0, 1, 2**; results must be reproducible | our own portable RNG (SplitMix64); greedy and local search are deterministic; the metaheuristic derives its random streams from the seed (and is exactly reproducible with `--max-daughters`, since a time stop depends on the machine's speed) |
| Ranking per run: `min(1, best cost among groups / our cost)` | every run counts: robustness first, then quality |
| Keep the greedy, local search and final method **available and comparable** | `--method` switch; one recorded experiment per stage; same protocol |
| The solver must be **general** (hidden instances) | instances are read as data; no hard-coded routes or tables |
| Report: method, benchmarking (feasibility, mean/best, dispersion, runtime), analysis, run instructions, AI use | `report/` (LaTeX), with tables and figures generated from `results/<experiment>/`; `docs/experiment_log.md` and `docs/ai_usage_log.md` |

## 4. Our approaches

### 4.1 Greedy constructor (Session 1)

**Intuition.** Cluster first, route second (the CFRS idea of Villegas et al.). Each
customer is served from the satellite closest to it. Each satellite then fills its trips
with the nearest customers. Finally, the open satellites are chained by nearest neighbour.
The method is deterministic, fast and easy to check.

**The three rules** (ties are always broken by the smallest id):

```
1. CLUSTER   each customer c → satellite argmin_s d(c, s)
2. TRIPS     for each satellite s with customers U_s (increasing id):
                 while U_s has unserved customers:
                     start a trip at s with load 0
                     repeat: add the nearest unserved customer of U_s that still fits (load + q ≤ QV)
                     until none fits → close the trip
3. MAIN TOUR start at the depot; repeatedly go to the nearest unvisited open satellite; return to the depot
```

**Why the result is always feasible:**

- the clusters partition the customers, so each customer lands in exactly one trip;
- capacity is checked *before* each insertion;
- since every `q_i ≤ QV`, an empty truck always accepts some customer, so the loop ends and
  no trip is empty;
- the tour visits exactly the satellites that have trips, each once.

The program also re-validates every solution with the scorer's rules before writing it.

**Complexity.** `O(N²)` to precompute distances, then `O(Σ m_s²) ≤ O(n²)` for the trips. A
run takes a few milliseconds, even for `n = 200`.

**Known limitation.** Rule 1 ignores the main-tour cost, so the greedy opens almost every
satellite (18 of 20 on the 100-20 instances). This was the main target of Session 2.
The full description, with the feasibility argument, is in Section 1 of the [report](report/main.tex).

### 4.2 Local search (Session 2)

**Intuition.** Start from the greedy solution and repeatedly apply the best small change
that lowers the cost, until no such change exists (a *local optimum*) or the time runs
out. The changes target exactly what the greedy fixed too early: the order of the
satellites on the main tour, the order inside trips, the trip of each customer, and the
satellites that are open.

**Two levels: what the search explores and what is derived.**

- **The search explores the trips:** which trip serves each customer, in which order,
  and from which satellite each trip leaves. These decisions define `S`, the set of
  satellites that have at least one trip.
- **The main tour is derived from `S`.** It depends only on which satellites are open,
  so it is not searched as a neighbourhood. It is computed by a fixed procedure,
  `main_tour(S)`, our "decoder" for the main tour:
  1. nearest neighbour from the depot (the Session 1 rule);
  2. then a descent on the sequence of **satellites**: 2-opt (reverse a segment of
     satellites) and or-opt (move one satellite), best move first, until neither
     improves.

  The result is cached per set `S`.

**Two different "2-opt".** The main-tour 2-opt works on **satellites**, inside
`main_tour(S)`. The intra-trip 2-opt works on the **customers** of one trip and is
neighbourhood 1 of the descent. In `--ops` and in the ablation they are `main` and
`2opt`.

| Component (`--ops`) | Acts on | Kind | When it runs |
|---|---|---|---|
| `main`: main-tour optimisation | order of the satellites on the main tour | part of `main_tour(S)`, not a move | once before the descent, and again whenever a move changes `S` |
| `2opt`: intra-trip 2-opt | order of the customers of one trip | neighbourhood 1 | first in every pass of the descent |
| `relocate` | trip and position of one customer | neighbourhood 2 | when 2-opt finds no improving move |
| `resat`: satellite change | satellite of a whole trip | neighbourhood 3 | when 2-opt and relocate find no improving move |

The three neighbourhoods (moves of the descent):

| Neighbourhood | Move | Arcs removed → added | Capacity / coverage |
|---|---|---|---|
| 2-opt (intra-trip) | reverse customers `ci…cj` of a trip | `(r[i-1],r[i])`, `(r[j],r[j+1])` → `(r[i-1],r[j])`, `(r[i],r[j+1])` | unchanged (same trip) |
| relocate | move customer `c` between `(u,v)` of the same or another trip | `(p,c)`, `(c,n)`, `(u,v)` → `(p,n)`, `(u,c)`, `(c,v)` | `load(B) + q_c ≤ QV` checked first; an emptied trip is deleted |
| satellite change | a whole trip leaves from satellite `s'` instead of `s` | `(s,c1)`, `(ck,s)` → `(s',c1)`, `(ck,s')` | unchanged (same customers) |

**Exact sequence of one run** (`--method ls`):

```
1. greedy (Session 1): clusters → trips → main tour by nearest neighbour
2. S ← satellites that have trips;  main tour ← main_tour(S)
       (nearest neighbour + 2-opt / or-opt on the satellites; done once, before the descent)
3. variable neighbourhood descent (VND), best improvement in each neighbourhood:
       repeat:
           best intra-trip 2-opt          if δ < −ε: apply, restart at 2-opt
           else best relocate             if δ < −ε: apply, restart at 2-opt
           else best satellite change     if δ < −ε: apply, restart at 2-opt
           else stop: local optimum       (or stop earlier when the deadline expires)
4. validate() + evaluate() → write the solution
```

**How the main tour follows the moves.** A relocate or satellite change may open or close
a satellite, which changes `S` into `S'`.

- **Evaluation.** The move's delta already includes `main_cost(S') − main_cost(S)`,
  where `main_cost(S')` comes from the same `main_tour` procedure. Closing a satellite
  is therefore judged with the main tour already re-optimised for `S'`, not with the
  old tour minus one stop.
- **Application.** The main tour becomes `main_tour(S')`.
- **Moves that keep `S`** (every intra-trip 2-opt and most relocates) leave the main
  tour unchanged: it depends only on `S`, so there is nothing to re-optimise.

The heuristic matched the exhaustive optimum on 1065/1065 tested sets of up to 8
satellites.

**Why this order: 2-opt → relocate → satellite change.** The order was chosen on
principle, not tuned on the results.

- **From local to structural.** The intra-trip 2-opt only reorders one trip (no change
  of load, assignment or satellites). Relocate changes the trip of one customer and can
  close a satellite. A satellite change moves a whole trip. Small changes are exhausted
  before larger ones are tried (the usual VND principle).
- **Large moves are judged on clean routes.** Because every improvement sends the search
  back to 2-opt, the trips are free of crossings whenever relocate or a satellite change
  is evaluated. This matters for the satellite change, whose delta depends on the first
  and last customers of the trip. It also comes after relocate, which leaves small trips
  that are easy to move to another satellite.
- **Cheapest first.** The first neighbourhood is scanned after every improvement, so it
  should be the cheapest. The 2-opt scan has a few hundred moves; the relocate scan has
  up to about 45 000 at n = 200.

**Ablation names.** A0–A4 (`results/session2_ls_ablation/`) are experiment configurations
that switch components on one at a time: greedy, `+ main`, `+ 2opt`, `+ relocate`,
`+ resat`. They are not steps of the algorithm. Each component's measured gain depends on
which components are already on, so it should be read as "what this step added in this
order".

**Incremental evaluation.** Each move is evaluated in O(1) from the arcs that change, and
the result is checked several ways:

- unit tests compare thousands of random deltas with `evaluate(after) − evaluate(before)`;
- a brute-force scan confirms that the final solutions are local optima;
- before writing, the solver re-validates the result and compares the tracked cost with
  `evaluate()`. If either check fails, it falls back to the greedy solution.

**Deliberately left out.**

- Customer exchange (swap), cut for time and scope.
- Randomness: the local search is deterministic, so the seed has no effect on it.

**Limitations.**

- The descent stops at the first local optimum, after at most 13 ms.
- Moving one customer at a time cannot merge trips when every intermediate step is
  worse, so the QV = 2000 instances do not exploit the larger truck.
- The random instances with 20 satellites keep 16–17 of them open.

These are the targets of Session 3. Details, formulas and the questions we expect:
Section 1 of the [report](report/main.tex).

### 4.3 Metaheuristic (Session 3)

**Intuition.** The local search stops at the first local optimum. The metaheuristic keeps
going until the time budget runs out:
1. take the current solution (the **mother**);
2. build 5 **daughters** from it with a small random perturbation;
3. improve each daughter with the local search;
4. keep the best daughter if it beats the mother;
5. after 10 generations, **restart** from a strong perturbation of the best solution
   found so far.

This is the **multi-start evolutionary local search (MS-ELS)** of Villegas et al. (2010,
§3.2), with our Session 2 local search inside.

**Perturbation through a giant tour.** The perturbation never edits the routes directly:

```
mother --Concat--> giant tour --Mutate(b)--> giant tour' --Split--> daughter --VND--> improved daughter
```

- **Concat** chains all customers in visiting order (satellites in main-tour order, then
  their trips).
- **Mutate** exchanges `b` random pairs of customers, with `b` from 1 to 4. It grows
  when a generation fails and resets when the mother improves.
- **Split** is a dynamic programme that cuts the order into trips of consecutive
  customers and picks each trip's satellite optimally, respecting the capacity. A
  one-customer trip always fits, so every daughter is feasible by construction.
- **Restarts** exchange `bpert = 10` pairs of the best solution's giant tour.

All parameters (`nc = 5`, `ni = 10`, `bmax = 4`, `bpert = 10`) are the paper's.

**Guarantees.**
- **Never worse than `ls`:** the first mother is the `ls` solution, and the returned
  solution is the best mother seen; every mother passes `validate()`.
- **On time:** the search stops at 28.5 s, leaving the 1.5 s margin for validation and
  writing.

**Our two additions, both measured, neither adopted:**
- **`--perturb sat`, the satellite kick.** One daughter per generation closes a
  satellite, or opens one by moving a block of 5–10 % of the customers to it. It
  targets what the local search cannot do: gather customers from several trips at a
  new satellite.
- **`--sampler pheromone`.** An ACO-style pheromone memory, kept across restarts,
  chooses which satellite to kick. It is not a full ACO.
- **Outcome:** neither beat the paper's method with statistical significance (sign
  test, p = 0.146 and 0.180). The default is therefore the paper's MS-ELS. The kick works locally
  (its daughters are accepted more often), but about 60 % of open kicks are rejected
  by Split and many kicks are undone by the local search.

Details, the differences from the paper and the questions we expect:
Section 1 of the [report](report/main.tex).

## 5. Repository structure

```
.
├── README.md                    this file
├── SUBMISSION.md                where each requested item is; how to run the final method
├── CLAUDE.md                    conventions and commands for the AI coding assistant
├── Makefile                     build / test / sanitize / bench / record / figures
├── pyproject.toml, uv.lock      analysis environment (uv)
├── requirements.txt             same analysis environment for pip
│
├── solver/                      C++17 solver (no dependencies)
│   ├── src/                     main · cli · json · instance · solution · solution_io · greedy ·
│   │                            main_tour · local_search · giant_tour · split · perturbation ·
│   │                            satellite_sampler · meta · timer · rng · platform
│   └── tests/                   unit_tests.cpp · local_search_tests.cpp · meta_tests.cpp · test_support.hpp
│                                + cases/*.json (edge-case instances)
│
├── configs/                     harness configurations, one per experiment
│   ├── session1_greedy.json     greedy (+ Reference nearest)
│   ├── session2_ls.json         greedy vs greedy + local search (+ Reference nearest)
│   ├── session2_ls_ablation.json  one configuration per local search component
│   ├── session3_meta.json       performance mode: greedy, ls, 3 metaheuristic variants, 30 s
│   ├── session3_budget.json     comparison mode: the same with 2500 VND calls, 10 seeds
│   └── final_submission.json    the submitted method alone, with the default options
│
├── scripts/                     Python standard library only
│   ├── sttrpsd_tools.py         runs the professor's `python -m sttrpsd …` from our repository
│   ├── check_all.py             integration tests against the official scorer
│   ├── bench.py                 runs one experiment in a fresh output/ directory
│   └── record.py                stores a run as results/<experiment>/
│
├── analysis/                    report figures and tables (matplotlib / seaborn / pandas, in .venv)
│   ├── data.py · style.py · plots.py
│   ├── make_figures.py
│   ├── compare.py               paper-style table, paired sign test, gap over time
│   └── report_assets.py         figures and tables of the report (make report-assets)
│
├── results/                     versioned experiment records
│   ├── reference/               BKS, CFRS and MS-ELS values from the paper
│   ├── session1_greedy/
│   ├── session2_ls/
│   ├── session2_ls_ablation/
│   ├── session3_meta/
│   └── session3_budget/
│
├── docs/                        experiment log, AI-usage log, README figures
├── report/                      report: main.pdf, main.tex, references.bib, figures/, tables/
├── third_party/imtma-2ia-combinopt2026/   professor's tools (git submodule, read-only)
├── data/                        copy of the 10 public instances (identical to the submodule's)
└── output/                      raw harness runs (ignored by git)
```

The paper and the course statement and slides are kept locally only (`original paper/`,
`project definition/`, ignored by git): the paper is copyrighted, and the statement is
distributed with the course.

## 6. Getting started

### 6.1 Requirements

| Tool | Needed for | Version |
|---|---|---|
| C++ compiler | the solver | any C++17 compiler: g++ ≥ 7 or clang ≥ 5 (we use Apple clang 21) |
| GNU make | build commands | 3.81 or newer. On Windows: MSYS2 / MinGW-w64 |
| Python | tests, scoring, benchmarks | **≥ 3.10**, standard library only |
| git | cloning from GitHub (not needed with the submitted archive) | any recent version |
| [uv](https://docs.astral.sh/uv/) *(or pip)* | **figures only** | uv ≥ 0.4, or pip with `requirements.txt` |

> On macOS the system `python3` may be 3.9. Add `PYTHON=python3.14` (or another Python
> ≥ 3.10) to the `make` commands below.

### 6.2 Get the code

**From the submitted archive:** extract it and open a terminal in `Group1_STTRPSD/`. It is
self-contained (the course tools are included), so git is not needed.

**From GitHub:**

```bash
git clone --recurse-submodules https://github.com/Giovanipt2/Single-Truck-and-Trailer-Routing-Problem-with-Satellite-Depots.git
cd Single-Truck-and-Trailer-Routing-Problem-with-Satellite-Depots
# already cloned without the submodule?
git submodule update --init
```

The professor's repository is pinned at commit `af7bcec` in
`third_party/imtma-2ia-combinopt2026/`. We never modify it.

### 6.3 Build

```bash
make            # → bin/sttrpsd_solver   (bin/sttrpsd_solver.exe on Windows)
```

This runs `g++ -std=c++17 -O2 -Wall -Wextra -pedantic` on all sources. There is no
`-march=native`, so the binary is portable. On Windows the build adds `-static -municode`,
which gives a standalone `.exe` that also accepts non-ASCII paths.

### 6.4 Run on one instance

```bash
mkdir -p output
./bin/sttrpsd_solver --instance third_party/imtma-2ia-combinopt2026/examples/toy.json \
                     --solution output/toy_solution.json --seed 0 --time-limit 30
# runs 28.5 s (the default metaheuristic uses the whole budget); stderr, last line:
# method=meta status=ok cost=41.549823185463147 time=28.500485s seed=0 greedy_cost=… ls_cost=… restarts=526848
#   generations=5268481 daughters=26342403 paper=26342403 … overshoot_ms=0.0 stop=deadline
#   config=perturb=paper,nc=5,ni=10,bmax=4,bpert=10
./bin/sttrpsd_solver --instance … --solution … --method ls        # Session 2 only: a few milliseconds
```

The local search and the metaheuristic also print one `trace t=<s> cost=<c>` line per
improvement of the best solution (at most 1000), which `scripts/record.py` collects for
the convergence figures.

| Argument | Meaning |
|---|---|
| `--instance PATH` | instance JSON (course format), required |
| `--solution PATH` | output solution JSON (its directory must exist), required |
| `--seed N` | nonnegative integer, default 0 |
| `--time-limit S` | wall-clock budget in seconds, default 30 |
| `--method NAME` | `meta` (default: greedy + local search + MS-ELS for the whole budget, the submitted method), `ls` (Session 2) or `greedy` (Session 1) |
| `--ops LIST` | `ls` only, for the Session 2 ablation: comma-separated subset of `main,2opt,relocate,resat` (default: all). Without `main`, the main tour is plain nearest neighbour |
| `--perturb paper\|sat` | `meta` only: the paper's perturbation (default), or the paper's plus one satellite kick per generation |
| `--sampler uniform\|pheromone` | `meta --perturb sat` only: how the kicked satellite is chosen (default: uniform) |
| `--max-daughters N` | `meta` only, comparison mode: stop after `N` daughters instead of the clock; the output is then identical for a given seed on any machine (`N = 2500` is the paper's budget) |

Exit codes: `0` success · `1` invalid or unreadable instance · `2` bad arguments ·
`3` no valid solution · `4` the output cannot be written.

Score that file with the **official checker**:

```bash
python3 scripts/sttrpsd_tools.py score --instance third_party/imtma-2ia-combinopt2026/examples/toy.json \
                                       --solution output/toy_solution.json
# → {"feasible": true, "cost": 41.54982318546315, …}   (exit code 0; 2 if infeasible)
```

### 6.5 Tests

```bash
make test       # ~32 000 C++ unit checks + ~570 integration checks with the official scorer (~15 s)
make sanitize   # the same suite under AddressSanitizer + UBSan (macOS/Linux)
```

The unit tests include the local search and metaheuristic checks:

- incremental deltas against full recomputation, on random instances;
- the edge cases of every move;
- brute-force confirmation of local optima;
- the main tour against exhaustive enumeration;
- Split against brute force (every cut × every satellite assignment) on tiny instances;
- the metaheuristic: feasible, never worse than `ls`, reproducible with
  `--max-daughters`, `m = 0` identical to the paper's variant;
- the satellite kicks and the pheromone bounds, persistence and probabilities.

The integration checks cover:

- the toy acceptance test of the greedy (exact solution and cost);
- feasibility of all public instances and edge cases, for `greedy` and `ls`;
- the default method is the paper's MS-ELS; the metaheuristic variants are feasible,
  never worse than `ls` and reproducible with `--max-daughters`;
- solver cost equal to scorer cost (≤ 1e-9 relative);
- local search never worse than the greedy, and the greedy equal to the recorded
  Session 1 costs;
- short time limits (`--time-limit 1`, and `0.5`, which forces `stop=deadline`);
- stderr size;
- paths with spaces and non-ASCII characters, and an unrelated working directory;
- atomic overwrite of an existing solution;
- error codes (including invalid `--ops`, `--perturb`, `--sampler`, `--max-daughters`);
- a recorded mini-benchmark.

## 7. Running experiments

An **experiment** is one harness configuration `configs/<experiment>.json`: 10 public
instances × seeds 0, 1, 2 × 30 s (the professor's protocol), except the comparison mode
below. It runs one or more solvers. The professor's nearest-neighbour constructor is
included as an unranked reference. Benchmarks run **in series** on an otherwise idle
machine, because the metaheuristic uses the whole time budget.

```bash
make bench EXPERIMENT=session2_ls                  # run only (output/session2_ls_<timestamp>/)
make bench EXPERIMENT=session2_ls RECORD=1         # run and store in results/session2_ls/
make bench EXPERIMENT=session2_ls RECORD=1 FORCE=1 # replace an existing record
make record EXPERIMENT=session2_ls RUN=output/session2_ls_<timestamp>   # store an earlier run
make figures EXPERIMENT=session2_ls                # figures → results/session2_ls/figures/
make bench EXPERIMENT=session2_ls_ablation RECORD=1 && make figures EXPERIMENT=session2_ls_ablation
make bench EXPERIMENT=session3_budget RECORD=1     # comparison mode, ~2 min
make bench EXPERIMENT=session3_meta RECORD=1       # performance mode, ~46 min
uv run python -m analysis.compare --experiment results/session3_budget \
    --solver "Group 1 — metaheuristic (paper MS-ELS)" --versus "Group 1 — metaheuristic + sat (uniform)"
```

| Experiment | Solvers | Purpose |
|---|---|---|
| `session1_greedy` | greedy (`--method greedy`), Reference nearest | Session 1 baseline |
| `session2_ls` | greedy, greedy + local search (`--method ls`), Reference nearest | the comparison required by the statement, in one harness run |
| `session2_ls_ablation` | A0 greedy, A1 `--ops main`, A2 `main,2opt`, A3 `main,2opt,relocate`, A4 all | contribution of each component |
| `session3_meta` | greedy, ls, meta paper (the default), meta + sat (uniform), meta + sat (pheromone), Reference nearest | **performance mode**: what we submit, 30 s, seeds 0–2 |
| `session3_budget` | the same solvers with `--max-daughters 2500` | **comparison mode**: the paper's budget of 2500 VND calls, seeds 0–9 (the paper's 10 runs); deterministic; used to choose the default |

To reproduce Session 1 or 2 exactly, use the tags `session1-greedy` and `session2-ls`,
or run their experiments: the configs pin `--method greedy` / `--method ls`.

The equivalent direct commands are `python3 scripts/bench.py --experiment … [--record]`
and `python3 scripts/record.py --run … --experiment …`. On Windows, `bench.py` derives a
copy of the configuration that points to the `.exe`.

**Where things go**

| Location | Versioned | Contents |
|---|---|---|
| `output/<experiment>_<timestamp>/` | no | raw harness run: `report.html`, `results.json`, `results.csv`, `runs/<solver>/<instance>/seed_<s>/` (solution + stdout/stderr) |
| `results/<experiment>/` | yes | the recorded experiment, see the table below |

| File in `results/<experiment>/` | Contents |
|---|---|
| `summary.md` | readable tables: leaderboard; per instance, the cost of **each seed**, mean, best, std, gap to BKS, satellites, trips, times |
| `per_instance.csv` | the same per instance × solver (`cost_seed0..2, mean_cost, best_cost, worst_cost, std_cost, mean_gap_bks_pct, …`) |
| `runs.csv` | one row per run: cost, main/trip cost, time, satellites, trips, gaps, normalised score; for the local search also `greedy_cost`, `iterations`, `moves_2opt/relocate/resat`, `stop`, `ops`; for the metaheuristic also `ls_cost`, `restarts`, `daughters`, kick counters (`close`, `open`), `overshoot_ms`, `config` |
| `traces.csv` | (time, cost) points per run, for convergence plots |
| `leaderboard.csv` | harness ranking |
| `results.json`, `report.html`, `results.csv` | official harness outputs; open `report.html` in a browser to inspect routes |
| `config.json`, `environment.json` | exact configuration, machine, compiler, flags, git commits |
| `solutions/<solver>/<instance>/seed_<s>.json` | every solution, in the harness `solutions_dir` layout (can be re-scored) |
| `figures/*.pdf, *.png` | report figures (PDF for LaTeX, PNG for Markdown) |

**Analysis environment (figures only)**

```bash
uv sync                                      # creates .venv/ with the pinned versions (uv.lock)
make figures EXPERIMENT=session2_ls          # = uv run python -m analysis.make_figures --experiment results/session2_ls
make figures EXPERIMENT=session2_ls_ablation # adds --ablation (an EXPERIMENT name containing "ablation")
make figures EXPERIMENT=session3_meta        # Session 3, performance mode (also session3_budget)
# compare several experiments in one set of figures:
uv run python -m analysis.make_figures --experiment results/session1_greedy \
       --experiment results/session3_meta --out output/combined_figures
```

Without uv: `python3 -m venv .venv && .venv/bin/pip install -r requirements.txt`, then
`.venv/bin/python -m analysis.make_figures …`.

**Report figures and tables.** `make report-assets` (= `uv run python -m analysis.report_assets`)
regenerates `report/figures/*.pdf` and the table bodies `report/tables/*.tex` from
`results/session3_meta`, `results/session3_budget` and `results/session2_ls_ablation`; no
number in the report's tables is typed by hand. The report (`report/main.tex`,
`references.bib`) compiles with pdfLaTeX + BibTeX, for example on Overleaf, or locally with
`cd report && tectonic main.tex`; the compiled version is `report/main.pdf`.

| Figure | What it shows |
|---|---|
| `cost_by_instance` | mean cost per instance and solver, best–worst seed whiskers, BKS |
| `gap_to_bks` | gap to the best-known solution (%) and the average, with the paper's CFRS for reference |
| `seed_dispersion` | one dot per seed plus the mean: how much the result depends on the seed |
| `runtime` | wall-clock time per run (log scale) against the 30 s limit |
| `cost_decomposition` | main tour vs truck trips |
| `satellites_opened` | satellites opened (vs available) and number of trips |
| `convergence_<instance>` | best cost over time, one line per seed (local search and metaheuristic) |
| `routes_<instance>` | route maps of every solver on the same instance |
| `ablation` | (`--ablation`) mean gap per cumulative configuration, one grey line per instance, paper CFRS for reference |

Colours always follow the method: greedy is blue, local search orange, metaheuristic aqua,
and references grey. A figure can therefore show one method or all three. Every plotting
function lives in [`analysis/plots.py`](analysis/plots.py).

## 8. Results

### Session 1 — greedy (10 public instances × 3 seeds, 30/30 feasible)

| Instance | Cost (all seeds) | Gap to BKS | Paper CFRS | Reference nearest | Time (s) |
|---|---:|---:|---:|---:|---:|
| STTRP-25-5-1-rd | 738.72 | +26.5 % | 696.73 | 786.39 | 0.006 |
| STTRP-25-5-2-rd | 719.38 | +41.5 % | 640.01 | 717.09 | 0.005 |
| STTRP-25-10-1-rd | 872.96 | +52.1 % | 789.70 | 786.39 | 0.004 |
| STTRP-50-5-2-c | 621.90 | +20.3 % | 574.17 | 828.41 | 0.006 |
| STTRP-50-10-1-c | 490.18 | +26.4 % | 471.43 | 929.30 | 0.006 |
| STTRP-50-10-2-c | 484.18 | +31.9 % | 460.36 | 780.84 | 0.006 |
| STTRP-100-20-1-rd | 1611.68 | +41.0 % | 1392.01 | 2168.98 | 0.005 |
| STTRP-100-20-2-rd | 1527.57 | +44.0 % | 1342.10 | 1637.08 | 0.005 |
| STTRP-200-10-1-c | 1188.93 | +44.5 % | 1004.80 | 2219.32 | 0.005 |
| STTRP-200-10-2-c | 1011.86 | +41.7 % | 878.59 | 1621.71 | 0.006 |

The greedy is deterministic, so the three seeds give identical costs. Its average gap to
BKS is **+37.0 %**, versus +86.6 % for the professor's reference. The reference is better
on 25-10-1-rd and, by a small margin, on 25-5-2-rd: it uses a single satellite, while the
greedy opens almost all of them. Full tables:
[results/session1_greedy/summary.md](results/session1_greedy/summary.md). Experiment
notes: [docs/experiment_log.md](docs/experiment_log.md).

<p align="center">
  <img src="results/session1_greedy/figures/gap_to_bks.png" width="760" alt="Gap to BKS">
</p>
<p align="center">
  <img src="results/session1_greedy/figures/routes_STTRP-50-10-1-c.png" width="760" alt="Route maps">
</p>

### Session 2 — greedy + local search (same instances, seeds and 30 s limit; 90/90 feasible)

| Instance | BKS | Paper CFRS | Greedy | Gap | Greedy + LS | Gap | Moves 2opt/reloc/resat | Sats open | Time (s) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| STTRP-25-5-1-rd | 584.03 | 696.73 | 738.72 | +26.5 % | 584.03 | +0.0 % | 8/6/0 | 4/5 | 0.004 |
| STTRP-25-5-2-rd | 508.48 | 640.01 | 719.38 | +41.5 % | 584.03 | +14.9 % | 5/4/0 | 4/5 | 0.003 |
| STTRP-25-10-1-rd | 573.96 | 789.70 | 872.96 | +52.1 % | 580.72 | +1.2 % | 7/6/1 | 5/10 | 0.004 |
| STTRP-50-5-2-c | 516.98 | 574.17 | 621.90 | +20.3 % | 560.17 | +8.4 % | 10/0/0 | 5/5 | 0.003 |
| STTRP-50-10-1-c | 387.83 | 471.43 | 490.18 | +26.4 % | 396.63 | +2.3 % | 15/10/2 | 7/10 | 0.006 |
| STTRP-50-10-2-c | 367.01 | 460.36 | 484.18 | +31.9 % | 405.61 | +10.5 % | 15/7/1 | 9/10 | 0.005 |
| STTRP-100-20-1-rd | 1143.10 | 1392.01 | 1611.68 | +41.0 % | 1263.75 | +10.6 % | 21/18/1 | 17/20 | 0.006 |
| STTRP-100-20-2-rd | 1060.75 | 1342.10 | 1527.57 | +44.0 % | 1196.98 | +12.8 % | 19/14/1 | 16/20 | 0.006 |
| STTRP-200-10-1-c | 822.52 | 1004.80 | 1188.93 | +44.5 % | 870.41 | +5.8 % | 57/54/1 | 9/10 | 0.012 |
| STTRP-200-10-2-c | 714.33 | 878.59 | 1011.86 | +41.7 % | 776.60 | +8.7 % | 54/39/1 | 9/10 | 0.013 |
| **Average gap** | | **+23.4 %** | | **+37.0 %** | | **+7.5 %** | | | |

- **Overall.** Greedy + local search lowers the average gap to the BKS from +37.0 % to
  **+7.5 %**, and beats the paper's CFRS heuristic on all 10 instances. The three seeds
  give identical results, and each run stops at a local optimum after at most 13 ms.
- **Ablation** (mean gap):

  | Configuration | greedy | + main tour | + 2-opt | + relocate | + satellite change |
  |---|---:|---:|---:|---:|---:|
  | Mean gap | 37.0 % | 29.3 % | 22.5 % | 11.4 % | 7.5 % |

- **Hypothesis.** Re-optimising the main tour and 2-opt inside trips recover what
  separates our greedy from the paper's CFRS (−5.5 % and −5.3 % of cost, as predicted).
  The largest single gain comes from relocate, which also closes satellites.

Full tables, ablation, hypothesis check and caveats:
[docs/experiment_log.md](docs/experiment_log.md) and
[results/session2_ls/summary.md](results/session2_ls/summary.md).

<p align="center">
  <img src="results/session2_ls_ablation/figures/ablation.png" width="640" alt="Ablation of the local search">
</p>
<p align="center">
  <img src="results/session2_ls/figures/routes_STTRP-50-10-1-c.png" width="760" alt="Route maps: greedy, local search, reference">
</p>

### Session 3 — metaheuristic (MS-ELS)

**Performance mode** (what we submit: 30 s, seeds 0, 1, 2; 180/180 feasible;
`results/session3_meta/`):

| Instance | BKS | Greedy | LS | **Meta (paper MS-ELS)**: mean (best) | Gap | + sat (uniform) | + sat (pheromone) |
|---|---:|---:|---:|---:|---:|---:|---:|
| 25-5-1-rd | 584.03 | 738.72 | 584.03 | 584.03 (584.03) | 0.00 % | 0.00 % | 0.00 % |
| 25-5-2-rd | 508.48 | 719.38 | 584.03 | 508.48 (508.48) | 0.00 % | 0.00 % | 0.00 % |
| 25-10-1-rd | 573.96 | 872.96 | 580.72 | 573.96 (573.96) | 0.00 % | 0.00 % | 0.00 % |
| 50-5-2-c | 516.98 | 621.90 | 560.17 | 516.98 (516.98) | 0.00 % | 0.00 % | 0.00 % |
| 50-10-1-c | 387.83 | 490.18 | 396.63 | 387.83 (387.83) | 0.00 % | 0.00 % | 0.00 % |
| 50-10-2-c | 367.01 | 484.18 | 405.61 | 367.01 (367.01) | 0.00 % | 0.00 % | 0.00 % |
| 100-20-1-rd | 1143.10 | 1611.68 | 1263.75 | 1144.91 (1144.91) | +0.16 % | +0.05 % | +0.16 % |
| 100-20-2-rd | 1060.75 | 1527.57 | 1196.98 | 1063.72 (1060.75) | +0.28 % | +0.56 % | +0.60 % |
| 200-10-1-c | 822.52 | 1188.93 | 870.41 | 825.09 (824.76) | +0.31 % | +0.30 % | +0.27 % |
| 200-10-2-c | 714.33 | 1011.86 | 776.60 | 718.71 (718.15) | +0.61 % | +0.66 % | +0.68 % |
| **Average gap** | | **+37.0 %** | **+7.5 %** | | **+0.14 %** | +0.16 % | +0.17 % |

- **Time.** Every metaheuristic run ends at about 28.5 s (worst harness time
  28.565 s, worst overshoot of the search 4.6 ms) and is never worse than `ls`.
- **Quality early in the run.** The mean gap of the best solution found so far is
  1.4 % after 0.1 s, 0.6 % after 1 s and 0.36 % after 5 s.

**Comparison mode** (2500 VND calls, the paper's budget; seeds 0–9;
`results/session3_budget/`):
- **Against the paper.** Our MS-ELS averages **+0.63 %** (best of 10 runs: +0.20 %),
  against **+0.29 %** (+0.07 %) for the paper's MS-ELS (its Table 6). The paper's VND
  is richer (5 neighbourhoods), so each of its calls achieves more; each of ours is
  far cheaper (0.01–0.9 ms).
- **Our additions are not significantly better** (sign test over 100 paired runs):

  | Variant | Mean gap | W / T / L vs paper | p |
  |---|---:|---|---:|
  | + satellite kick (uniform) | +0.57 % | 26 / 56 / 18 | 0.146 |
  | + satellite kick (pheromone) | +0.57 % | 25 / 57 / 18 | 0.180 |

By the decision rule fixed before the runs (adopt a more complex variant only if
p < 0.05), the submitted default is the paper's MS-ELS. Full tables, kick statistics
and discussion: [docs/experiment_log.md](docs/experiment_log.md).

<p align="center">
  <img src="results/session3_meta/figures/convergence_STTRP-100-20-1-rd.png" width="720" alt="Convergence of the metaheuristic variants">
</p>

## 9. How the code works

**From input to output** (one harness run):

1. The **harness** reads `configs/<experiment>.json` and, for each instance and seed, starts
   `bin/sttrpsd_solver --instance … --solution …/solution.json --seed s --time-limit 30`.
2. **`main`** starts a `Stopwatch` on its first line. It parses the arguments (`cli`) and
   creates a `Deadline` (30 s − 1.5 s) and an `Rng(seed)`.
3. **`Instance::load`** reads the file and parses the JSON (`json`). It validates the data,
   renumbers the nodes densely (depot 0, satellites, customers, each sorted by id), builds
   the N×N distance matrix and sorts the satellites by distance for each customer.
4. **`solve()`** dispatches on `--method`.
   - `greedy` runs `build_greedy` (cluster → trips → main tour).
   - `ls` then runs `local_search`: the main tour is replaced by `main_tour(S)`, and
     the VND applies the best 2-opt / relocate / satellite-change move until none
     improves or the deadline expires.
   - `meta` (the default) runs `run_meta`: the local search first, then the MS-ELS
     (Concat → Mutate → Split → VND, with restarts) until the deadline. It returns the
     best validated solution, never worse than `ls`.
   - For `ls`, the result is re-validated and its tracked cost compared with
     `evaluate()`; if either check fails, the greedy solution is used instead. For
     `meta`, an invalid result would be replaced by the `ls` solution.
5. **`validate()`** applies the scorer's rules. If it fails, the solver uses
   `build_trivial()`, which is validated as well.
6. **`evaluate()`** recomputes the full cost. This is the source of truth.
7. **`solution_to_json`** writes the official format with the original ids, and
   **`write_file_atomically`** saves it (temporary file + rename).
8. Trace lines (`trace t=… cost=…`, local search and metaheuristic) and one final
   summary line go to stderr (`method=… status=… cost=… time=… seed=…`, plus the move
   counts for `ls`, or the restarts, daughters, kick counters, `overshoot_ms` and
   configuration for `meta`). The process then exits with code 0.
9. The **harness** re-scores the file with the official checker and aggregates the
   results. `scripts/record.py` then stores everything in `results/<experiment>/`.

| Module (`solver/src/`) | Responsibility |
|---|---|
| `main.cpp` | orchestration, `--method` dispatch, fallback, exit codes |
| `cli.*` | command-line options and the list of available methods |
| `json.*` | minimal JSON parser: any key order, unknown fields ignored, UTF-8/BOM/escapes |
| `instance.*` | immutable instance, dense indices, distance matrix, nearest satellites |
| `solution.*` | `Solution` / `Trip`, `evaluate()`, `validate()` |
| `solution_io.*` | JSON writer and reader |
| `greedy.*` | Session 1 constructor and the trivial fallback |
| `main_tour.*` | main tour as a function of the open satellites (nearest neighbour + 2-opt/or-opt) and its cache |
| `local_search.*` | Session 2: the three neighbourhoods (delta, best move, apply) and the VND loop |
| `giant_tour.*` | Session 3: Concat (solution → customer order) and Mutate (exchange pairs) |
| `split.*` | Session 3: optimal cut of a customer order into trips and satellites (dynamic programme) |
| `perturbation.*` | Session 3: how a daughter is built (paper: Mutate + Split; satellite kick) |
| `satellite_sampler.*` | Session 3: which satellite the kick chooses (uniform or pheromone) |
| `meta.*` | Session 3: the MS-ELS loop, its parameters and counters |
| `timer.hpp` / `rng.hpp` | `Stopwatch` + `Deadline`; portable SplitMix64 generator |
| `platform.*` | OS-specific code: atomic replace, UTF-8 paths on Windows |

## 10. Team and use of generative AI

| Member |
|---|
| Giovani Mambrim Leme |
| Dhruv Gupta |
| Yanis Blot |
| Abdelbasset el Hamrit |

Generative AI was used under the team's direction: Claude (chat) for planning and design
discussions, and Claude Code as an implementation assistant. Every suggestion was checked
with compilation, tests and the official scorer. The log of exchanges and decisions is in
[docs/ai_usage_log.md](docs/ai_usage_log.md); each member's contributions are stated in
Section 5 of the report.

## 11. References

- J. G. Villegas, C. Prins, C. Prodhon, A. L. Medaglia and N. Velasco (2010). *GRASP/VND
  and multi-start evolutionary local search for the single truck and trailer routing
  problem with satellite depots.* Engineering Applications of Artificial Intelligence
  23(5), 780–794. [doi:10.1016/j.engappai.2010.01.013](https://doi.org/10.1016/j.engappai.2010.01.013)
- Course tools, instances and statement: [twktheainur/imtma-2ia-combinopt2026](https://github.com/twktheainur/imtma-2ia-combinopt2026)
  (submodule, commit `af7bcec`)
- Benchmark data: [VRP-REP dataset 2022-0001](https://vrp-rep.org/datasets/item/villegas-et-al-2010.html)
  and the [author's download page](https://juangvillegas.com/download/)
