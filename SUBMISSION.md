# Submission — Group 1

STTRPSD course project, IMT Mines Alès. Giovani Mambrim Leme, Dhruv Gupta, Yanis Blot,
Abdelbasset el Hamrit.

## Where to find each item (statement, Section 7.3)

| Requested item | Location |
|---|---|
| Report | [`report/main.pdf`](report/main.pdf) (sources in `report/`) |
| Source code | `solver/src/` (C++17, no dependency); tests in `solver/tests/`; tooling in `scripts/` and `analysis/` |
| Environment and dependencies | [`README.md`, Section 6.1](README.md#61-requirements), and Section 4 of the report; Python packages for the figures only: `pyproject.toml`, `uv.lock`, `requirements.txt` |
| Final metaheuristic: command and harness configuration | below; [`configs/final_submission.json`](configs/final_submission.json) |
| Greedy and local-search versions | same executable, `--method greedy` and `--method ls` |
| Final parameters | MS-ELS: `nc=5, ni=10, bmax=4, bpert=10`; stops at 28.5 s of the 30 s limit (Table 1 of the report) |
| Seeds | 0, 1, 2 for the 30 s protocol; 0–9 for the additional comparison with a fixed number of local search calls |
| Results behind the report's tables | `results/session3_meta/` (Tables 2–3), `results/session3_budget/` (Tables 4–6), `results/session2_ls_ablation/` (Figure 3); every solution file is included |

## Build and run

Needs a C++17 compiler (g++ ≥ 7 or clang ≥ 5) and GNU make. From this directory:

```bash
make
bin/sttrpsd_solver --instance <instance.json> --solution <solution.json> --seed 0 --time-limit 30
```

With these four arguments the solver runs the **submitted method** (the metaheuristic). It
uses one thread, no network and no prompt. On Windows, build with MSYS2/MinGW-w64; the
executable is `bin/sttrpsd_solver.exe`.

Command for the harness (the executable path is relative to the configuration file, as in
`configs/final_submission.json`):

```json
["../bin/sttrpsd_solver", "--instance", "{instance}", "--solution", "{solution}",
 "--seed", "{seed}", "--time-limit", "{time_limit}"]
```

## Check and reproduce

Needs Python ≥ 3.10, standard library only (`PYTHON=...` selects another interpreter).

```bash
make test                                # unit tests + official scorer, about 15 s
make bench EXPERIMENT=final_submission   # submitted method, 10 instances x 3 seeds, about 15 min
make bench EXPERIMENT=session3_meta      # Tables 2-3: the three stages, about 46 min
make bench EXPERIMENT=session3_budget    # Tables 4-6, about 2 min, deterministic
```

Each benchmark writes to a new directory in `output/`. The course tools (commit `af7bcec`)
are included unmodified in `third_party/`.
