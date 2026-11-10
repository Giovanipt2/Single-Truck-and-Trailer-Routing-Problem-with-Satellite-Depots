# STTRPSD solver — Group 1 (IMT Mines Alès, metaheuristics project)

Solver for the **Single Truck and Trailer Routing Problem with Satellite Depots**
(Villegas et al., 2010), built over three sessions:

| Session | Method (`--method`) | Status |
|---|---|---|
| 1 — greedy constructor | `greedy` (default) | done |
| 2 — local search | to be added | — |
| 3 — metaheuristic | to be added | — |

The solver is a single C++17 executable with no external dependency. It follows the
course solver contract (`--instance`, `--solution`, `--seed`, `--time-limit`) and is
evaluated with the professor's tools, included as a git submodule.

## 1. Requirements

| Tool | Version used / minimum | Notes |
|---|---|---|
| C++ compiler | Apple clang 21 (macOS); any **g++ ≥ 7 or clang ≥ 5** with C++17 | `make` uses `g++` by default (on macOS `g++` is clang) |
| GNU make | 3.81 or newer | Windows: MSYS2 / MinGW-w64 (`mingw32-make` or `make` in the MSYS2 shell) |
| Python | **3.10 or newer** (3.14.8 used) | only for tests, scoring and benchmarks; standard library only |
| git | any recent version | to fetch the submodule |

On macOS the system `python3` may be 3.9. Use a newer one, e.g. `PYTHON=python3.14`
in the `make` commands below.

## 2. Get the code

```bash
git clone --recurse-submodules https://github.com/Giovanipt2/Single-Truck-and-Trailer-Routing-Problem-with-Satellite-Depots.git
cd Single-Truck-and-Trailer-Routing-Problem-with-Satellite-Depots
```

If the repository was cloned without `--recurse-submodules`, fetch the course tools with:

```bash
git submodule update --init
```

`third_party/imtma-2ia-combinopt2026/` is the professor's repository, pinned at commit
`af7bcec`. It is **read-only** for us. We reference it as a submodule instead of copying
it, because it has no licence file and the pinned commit records exactly which evaluator
we used.

## 3. Build

From the repository root:

```bash
make
```

This produces **`bin/sttrpsd_solver`** (`bin/sttrpsd_solver.exe` on Windows). The build
command is:

```
g++ -std=c++17 -O2 -Wall -Wextra -pedantic -o bin/sttrpsd_solver solver/src/*.cpp
```

There is no `-march=native`, so the binary also runs on other machines of the same
platform. On Windows the Makefile adds `-static -municode`, which gives a standalone
`.exe` that accepts non-ASCII paths. Other targets:

| Command | Effect |
|---|---|
| `make test` | C++ unit tests + integration checks against the official scorer |
| `make sanitize` | same tests built with AddressSanitizer + UndefinedBehaviorSanitizer (macOS/Linux) |
| `make bench` | full benchmark with the official harness (new directory under `output/`) |
| `make clean` | remove `bin/` and `build/` |

Add `PYTHON=python3.14` (or another Python ≥ 3.10) to `test`, `sanitize` and `bench`
if needed.

## 4. Run the solver on one instance

```bash
./bin/sttrpsd_solver --instance third_party/imtma-2ia-combinopt2026/examples/toy.json \
                     --solution output/toy_solution.json --seed 0 --time-limit 30
```

| Argument | Meaning |
|---|---|
| `--instance PATH` | instance JSON (course format) — required |
| `--solution PATH` | where to write the solution JSON; the directory must exist — required |
| `--seed N` | nonnegative integer, default 0 (the greedy is deterministic; the seed is recorded) |
| `--time-limit S` | wall-clock budget in seconds, default 30 |
| `--method NAME` | algorithm, default `greedy` (the only one in Session 1) |

The solution file contains exactly the schema fields (`schema_version`, `instance`,
`main_route`, `truck_routes`, `metadata`). It is written atomically: a temporary file in
the same directory is renamed over the target. One line goes to stderr, for example:

```
method=greedy status=ok cost=41.549823185463147 time=0.001s seed=0
```

Exit codes: `0` success, `1` unreadable or invalid instance, `2` bad arguments,
`3` no valid solution, `4` the solution cannot be written.

## 5. Score a solution with the official checker

```bash
python3 scripts/sttrpsd_tools.py score --instance third_party/imtma-2ia-combinopt2026/examples/toy.json \
                                       --solution output/toy_solution.json
```

`scripts/sttrpsd_tools.py` forwards its arguments to the professor's `python -m sttrpsd`
with `PYTHONPATH` set to the submodule. `score` prints JSON (`"feasible": true`,
`"cost": 41.54982318546315`) and exits with 0 if the solution is feasible, 2 otherwise.
The equivalent manual command is `PYTHONPATH=third_party/imtma-2ia-combinopt2026 python3 -m sttrpsd score ...`.
In PowerShell, set `$env:PYTHONPATH="third_party/imtma-2ia-combinopt2026"` first.

## 6. Reproduce the benchmark from a clean directory

```bash
git clone --recurse-submodules <repository URL> && cd <repository>
make
python3 scripts/bench.py              # or: make bench PYTHON=python3.14
```

`scripts/bench.py` creates a **new** directory `output/session1_<YYYYmmdd-HHMMSS>/`,
because the harness refuses to reuse one. It runs the official harness with
`configs/session1.json` (`configs/session1_windows.json` on Windows, which points to the
`.exe`): 10 public instances × seeds 0, 1, 2, 30 s per run. The run includes our greedy
(ranked) and the professor's "Reference nearest" constructor (unranked, for comparison).
It produces:

| File | Contents |
|---|---|
| `report.html` | self-contained interactive report (open it in a browser) |
| `results.json` | full run data, solutions, hashes, environment, leaderboard |
| `results.csv` | one row per run (cost, time, status, …) |
| `runs/` | each solution file plus stdout/stderr logs |

To store a run in the repository (per-instance table with gaps to the paper's
best-known solutions):

```bash
python3 scripts/summarize.py output/session1_<timestamp>/results.csv --record results/session1
```

The harness can also be called directly:
`python3 scripts/sttrpsd_tools.py benchmark --config configs/session1.json --output output/<new directory>`.

## 7. Session 1 results (public instances)

The greedy is feasible on 30/30 runs and takes under 0.01 s per run. Its average gap to
the best-known solutions is +37.0%. The three seeds give identical costs because the
method is deterministic. Full table: [results/session1/summary.md](results/session1/summary.md).
Experimental details: [docs/experiment_log.md](docs/experiment_log.md).
Method: [docs/session1_method.md](docs/session1_method.md).

## 8. Repository layout

```
Makefile                 build / test / sanitize / bench (run from the root)
solver/src/              C++17 sources (one module per responsibility, see below)
solver/tests/            unit_tests.cpp + cases/*.json (edge-case instances)
configs/                 harness configurations (POSIX and Windows)
scripts/                 Python tools: sttrpsd_tools.py, check_all.py, bench.py, summarize.py
results/                 versioned results (session1/) and paper reference values
docs/                    method description, experiment log, generative-AI usage log
third_party/             professor's repository (git submodule, read-only)
data/                    copy of the 10 public instances (byte-identical to the submodule's)
report/                  LaTeX report
output/                  benchmark outputs (ignored by git)
```

| Module | Responsibility |
|---|---|
| `main.cpp` | read → solve → validate (fallback if needed) → write → log |
| `cli.*` | command-line options |
| `json.*` | minimal JSON parser (any key order, unknown fields ignored, UTF-8) |
| `instance.*` | immutable instance, dense node indices, distance matrix, nearest satellites |
| `solution.*` | solution representation, full cost `evaluate()`, `validate()` |
| `solution_io.*` | JSON writer/reader |
| `greedy.*` | Session 1 constructor and the trivial fallback |
| `timer.hpp`, `rng.hpp` | time budget (`Deadline`) and portable random generator |
| `platform.*` | OS-specific code: atomic rename, UTF-8 paths on Windows |

## 9. Sources

- J. G. Villegas, C. Prins, C. Prodhon, A. L. Medaglia, N. Velasco (2010). *GRASP/VND and
  multi-start evolutionary local search for the single truck and trailer routing problem
  with satellite depots.* Engineering Applications of Artificial Intelligence 23(5),
  780–794. doi:10.1016/j.engappai.2010.01.013
- Course tools and instances: https://github.com/twktheainur/imtma-2ia-combinopt2026
  (submodule, commit `af7bcec`).
