<div align="center">

# Single Truck and Trailer Routing with Satellite Depots

**Greedy construction, local search and a metaheuristic for the STTRPSD**

Group 1 — Metaheuristics course project, IMT Mines Alès (2026)

![C++17](https://img.shields.io/badge/solver-C%2B%2B17-00599C)
![no dependencies](https://img.shields.io/badge/solver%20dependencies-none-2ea44f)
![Python 3.10+](https://img.shields.io/badge/tools-Python%203.10%2B-3776AB)
![status](https://img.shields.io/badge/status-session%201%20of%203-orange)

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
| Session 1 — greedy constructor | `greedy` (default) | ✅ done | +37.0 % |
| Session 2 — local search | `local_search` | ⏳ planned | – |
| Session 3 — metaheuristic | to be decided | ⏳ planned | – |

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
| Seeds **0, 1, 2**; results must be reproducible | our own portable RNG (SplitMix64); the greedy is deterministic |
| Ranking per run: `min(1, best cost among groups / our cost)` | every run counts: robustness first, then quality |
| Keep the greedy, local search and final method **available and comparable** | `--method` switch; one recorded experiment per stage; same protocol |
| The solver must be **general** (hidden instances) | instances are read as data; no hard-coded routes or tables |
| Report: method, benchmarking (feasibility, mean/best, dispersion, runtime), analysis, run instructions, AI use | `results/<experiment>/` tables and figures, this README, `docs/` |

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
satellite (18 of 20 on the 100-20 instances). This is the main target of Session 2.
Details: [docs/session1_method.md](docs/session1_method.md).

### 4.2 Local search (Session 2)

*Planned.* We will start from the greedy solution and apply descent with neighbourhoods
that act on the decisions the greedy fixed:

- intra-trip 2-opt;
- customer relocation and exchange between trips;
- moving a customer or a trip to another satellite;
- **opening and closing satellites**;
- 2-opt on the main tour.

The stopping rule is no improving move left, or the deadline. Incremental move evaluations
will be checked against the full `evaluate()`.

### 4.3 Metaheuristic (Session 3)

*Planned.* A metaheuristic that escapes local optima. Candidates inspired by the paper are
multi-start evolutionary local search and GRASP/VND. It will reuse the constructor and the
local-search operators within the 30 s budget.

## 5. Repository structure

```
.
├── README.md                    this file
├── CLAUDE.md                    conventions and commands for the AI coding assistant
├── Makefile                     build / test / sanitize / bench / record / figures
├── pyproject.toml, uv.lock      analysis environment (uv)
├── requirements.txt             same analysis environment for pip
│
├── solver/                      C++17 solver (no dependencies)
│   ├── src/                     main · cli · json · instance · solution · solution_io · greedy · timer · rng · platform
│   │                            (+ local_search, metaheuristic in Sessions 2–3)
│   └── tests/                   unit_tests.cpp + cases/*.json (edge-case instances)
│
├── configs/                     harness configurations, one per experiment
│   └── session1_greedy.json     (+ session2_local_search, session3_metaheuristic, final_comparison)
│
├── scripts/                     Python standard library only
│   ├── sttrpsd_tools.py         runs the professor's `python -m sttrpsd …` from our repository
│   ├── check_all.py             integration tests against the official scorer
│   ├── bench.py                 runs one experiment in a fresh output/ directory
│   └── record.py                stores a run as results/<experiment>/
│
├── analysis/                    report figures (matplotlib / seaborn, in .venv)
│   ├── data.py · style.py · plots.py
│   └── make_figures.py
│
├── results/                     versioned experiment records
│   ├── reference/               BKS and CFRS values from the paper
│   └── session1_greedy/         (+ session2_local_search, session3_metaheuristic, final_comparison)
│
├── docs/                        method notes, experiment log, AI-usage log, README figures
├── report/                      LaTeX report
├── third_party/imtma-2ia-combinopt2026/   professor's tools (git submodule, read-only)
├── data/                        copy of the 10 public instances (identical to the submodule's)
├── original paper/ · project definition/  paper, project statement and slides (PDF)
└── output/                      raw harness runs (ignored by git)
```

## 6. Getting started

### 6.1 Requirements

| Tool | Needed for | Version |
|---|---|---|
| C++ compiler | the solver | any C++17 compiler: g++ ≥ 7 or clang ≥ 5 (we use Apple clang 21) |
| GNU make | build commands | 3.81 or newer. On Windows: MSYS2 / MinGW-w64 |
| Python | tests, scoring, benchmarks | **≥ 3.10**, standard library only |
| git | submodule | any recent version |
| [uv](https://docs.astral.sh/uv/) *(or pip)* | **figures only** | uv ≥ 0.4, or pip with `requirements.txt` |

> On macOS the system `python3` may be 3.9. Add `PYTHON=python3.14` (or another Python
> ≥ 3.10) to the `make` commands below.

### 6.2 Clone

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
# stderr: method=greedy status=ok cost=41.549823185463147 time=0.000646s seed=0
```

| Argument | Meaning |
|---|---|
| `--instance PATH` | instance JSON (course format), required |
| `--solution PATH` | output solution JSON (its directory must exist), required |
| `--seed N` | nonnegative integer, default 0 |
| `--time-limit S` | wall-clock budget in seconds, default 30 |
| `--method NAME` | `greedy` (default); later `local_search`, … |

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
make test       # 173 C++ unit checks + ~190 integration checks with the official scorer
make sanitize   # the same suite under AddressSanitizer + UBSan (macOS/Linux)
```

The integration checks cover:

- the toy acceptance test (exact solution and cost);
- feasibility of all public instances and edge cases;
- solver cost equal to scorer cost (≤ 1e-9 relative);
- paths with spaces and non-ASCII characters, and an unrelated working directory;
- atomic overwrite of an existing solution;
- error codes;
- a recorded mini-benchmark.

## 7. Running experiments

An **experiment** is one harness configuration `configs/<experiment>.json`: 10 public
instances × seeds 0, 1, 2 × 30 s. It runs one or more solvers. The professor's
nearest-neighbour constructor is included as an unranked reference.

```bash
make bench EXPERIMENT=session1_greedy              # run only (output/session1_greedy_<timestamp>/)
make bench EXPERIMENT=session1_greedy RECORD=1     # run and store in results/session1_greedy/
make bench EXPERIMENT=session1_greedy RECORD=1 FORCE=1   # replace an existing record
make record EXPERIMENT=session1_greedy RUN=output/session1_greedy_<timestamp>   # store an earlier run
make figures EXPERIMENT=session1_greedy            # figures → results/session1_greedy/figures/
```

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
| `runs.csv` | one row per run: cost, main/trip cost, time, satellites, trips, gaps, normalised score |
| `traces.csv` | (time, cost) points per run, for convergence plots |
| `leaderboard.csv` | harness ranking |
| `results.json`, `report.html`, `results.csv` | official harness outputs; open `report.html` in a browser to inspect routes |
| `config.json`, `environment.json` | exact configuration, machine, compiler, flags, git commits |
| `solutions/<solver>/<instance>/seed_<s>.json` | every solution, in the harness `solutions_dir` layout (can be re-scored) |
| `figures/*.pdf, *.png` | report figures (PDF for LaTeX, PNG for Markdown) |

**Analysis environment (figures only)**

```bash
uv sync                                      # creates .venv/ with the pinned versions (uv.lock)
make figures EXPERIMENT=session1_greedy      # = uv run python -m analysis.make_figures --experiment results/session1_greedy
# compare several experiments in one set of figures:
uv run python -m analysis.make_figures --experiment results/session1_greedy \
       --experiment results/session2_local_search --out results/final_comparison/figures
```

Without uv: `python3 -m venv .venv && .venv/bin/pip install -r requirements.txt`, then
`.venv/bin/python -m analysis.make_figures …`.

| Figure | What it shows |
|---|---|
| `cost_by_instance` | mean cost per instance and solver, best–worst seed whiskers, BKS |
| `gap_to_bks` | gap to the best-known solution (%) and the average, with the paper's CFRS for reference |
| `seed_dispersion` | one dot per seed plus the mean: how much the result depends on the seed |
| `runtime` | wall-clock time per run (log scale) against the 30 s limit |
| `cost_decomposition` | main tour vs truck trips |
| `satellites_opened` | satellites opened (vs available) and number of trips |
| `convergence_<instance>` | best cost over time (local search and metaheuristic) |
| `routes_<instance>` | route maps of every solver on the same instance |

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

### Session 2 — local search

*To be added.*

### Session 3 — metaheuristic and final comparison

*To be added.*

## 9. How the code works

**From input to output** (one harness run):

1. The **harness** reads `configs/<experiment>.json` and, for each instance and seed, starts
   `bin/sttrpsd_solver --instance … --solution …/solution.json --seed s --time-limit 30`.
2. **`main`** starts a `Stopwatch` on its first line. It parses the arguments (`cli`) and
   creates a `Deadline` (30 s − 1.5 s) and an `Rng(seed)`.
3. **`Instance::load`** reads the file and parses the JSON (`json`). It validates the data,
   renumbers the nodes densely (depot 0, satellites, customers, each sorted by id), builds
   the N×N distance matrix and sorts the satellites by distance for each customer.
4. **`solve()`** dispatches on `--method`. Session 1 runs `build_greedy` (cluster →
   trips → main tour).
5. **`validate()`** applies the scorer's rules. If it fails, the solver uses
   `build_trivial()`, which is validated as well.
6. **`evaluate()`** recomputes the full cost. This is the source of truth.
7. **`solution_to_json`** writes the official format with the original ids, and
   **`write_file_atomically`** saves it (temporary file + rename).
8. One line goes to stderr (`method=… status=… cost=… time=…`), then the process exits
   with code 0.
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
| `timer.hpp` / `rng.hpp` | `Stopwatch` + `Deadline`; portable SplitMix64 generator |
| `platform.*` | OS-specific code: atomic replace, UTF-8 paths on Windows |

## 10. Team and use of generative AI

| Member |
|---|
| Giovani Mambrim Leme |
| Dhruv Gupta |
| Yanis Blot |
| Abdelbasset el Hamrit |

Generative AI (Claude Code) was used as an implementation assistant under the team's
direction. Every suggestion was checked with compilation, tests and the official scorer.
The log of exchanges, of the decisions taken and of each member's contributions is in
[docs/ai_usage_log.md](docs/ai_usage_log.md).

## 11. References

- J. G. Villegas, C. Prins, C. Prodhon, A. L. Medaglia and N. Velasco (2010). *GRASP/VND
  and multi-start evolutionary local search for the single truck and trailer routing
  problem with satellite depots.* Engineering Applications of Artificial Intelligence
  23(5), 780–794. [doi:10.1016/j.engappai.2010.01.013](https://doi.org/10.1016/j.engappai.2010.01.013)
- Course tools, instances and statement: [twktheainur/imtma-2ia-combinopt2026](https://github.com/twktheainur/imtma-2ia-combinopt2026)
  (submodule, commit `af7bcec`)
- Benchmark data: [VRP-REP dataset 2022-0001](https://vrp-rep.org/datasets/item/villegas-et-al-2010.html)
  and the [author's download page](https://juangvillegas.com/download/)
