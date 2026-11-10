# Experiment log

Each entry records the environment, the exact commands and the results, so the tables
can be reproduced. This file feeds the "Benchmarking and result presentation" section
of the report.

## Session 1 — greedy constructor (2026-11-10)

### Environment

| Item | Value |
|---|---|
| Machine | Apple MacBook Pro, Apple M5 Pro (18 cores), 48 GiB RAM |
| OS | macOS 27.2 (build 26B123), arm64 |
| Compiler | Apple clang 21.0.0 (clang-2100.4.1.1) |
| Flags | `-std=c++17 -O2 -Wall -Wextra -pedantic` (no `-march=native`) |
| Python (tools) | 3.14.8 (Homebrew) |
| Course tools | submodule `third_party/imtma-2ia-combinopt2026` @ `af7bcec` (sttrpsd 1.0.1) |
| Protocol | 10 public instances × seeds {0, 1, 2}, 30 s wall-clock limit per run, sequential runs |

The harness pins each run to one CPU only on Linux. On macOS runs are sequential but
not pinned. The greedy is single-threaded anyway.

### Commands

```bash
make                                   # bin/sttrpsd_solver
make test PYTHON=python3.14            # 173 unit checks + 189 integration checks: all pass
make sanitize PYTHON=python3.14        # same suite under ASan + UBSan: all pass, no report
make bench EXPERIMENT=session1_greedy RECORD=1 FORCE=1 PYTHON=python3.14   # run + record results/session1_greedy/
uv sync && make figures EXPERIMENT=session1_greedy                           # results/session1_greedy/figures/
```

### Results

All 30 runs of the group's greedy are feasible according to the official scorer. The
three seeds give **identical costs** (standard deviation 0) because the method is
deterministic. The solver's internal cost matches the scorer's within 2·10⁻¹⁶ relative
(checked by `scripts/check_all.py`). Times are the harness's wall-clock measurements,
process start-up included.

| Instance | Paper # | Greedy cost | BKS | Gap to BKS | Paper CFRS | Gap to CFRS | Reference nearest | Mean time (s) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| STTRP-25-5-1-rd | 3 | 738.72 | 584.03 | +26.5% | 696.73 | +6.0% | 786.39 | 0.006 |
| STTRP-25-5-2-rd | 4 | 719.38 | 508.48 | +41.5% | 640.01 | +12.4% | 717.09 | 0.005 |
| STTRP-25-10-1-rd | 7 | 872.96 | 573.96 | +52.1% | 789.70 | +10.5% | 786.39 | 0.004 |
| STTRP-50-5-2-c | 10 | 621.90 | 516.98 | +20.3% | 574.17 | +8.3% | 828.41 | 0.006 |
| STTRP-50-10-1-c | 13 | 490.18 | 387.83 | +26.4% | 471.43 | +4.0% | 929.30 | 0.006 |
| STTRP-50-10-2-c | 14 | 484.18 | 367.01 | +31.9% | 460.36 | +5.2% | 780.84 | 0.006 |
| STTRP-100-20-1-rd | 23 | 1611.68 | 1143.10 | +41.0% | 1392.01 | +15.8% | 2168.98 | 0.005 |
| STTRP-100-20-2-rd | 24 | 1527.57 | 1060.75 | +44.0% | 1342.10 | +13.8% | 1637.08 | 0.005 |
| STTRP-200-10-1-c | 25 | 1188.93 | 822.52 | +44.5% | 1004.80 | +18.3% | 2219.32 | 0.005 |
| STTRP-200-10-2-c | 26 | 1011.86 | 714.33 | +41.7% | 878.59 | +15.2% | 1621.71 | 0.006 |

Average gap to BKS: **+37.0%**. The paper's CFRS averages +26.17% over the full
32-instance set (Table 5).

BKS and CFRS come from Villegas et al. (2010), Tables 2 and 5. The public instances
were matched to the paper's numbers through (n, p, QV, type), and all ten values
check out. Reference values: [results/reference/bks_villegas2010.csv](../results/reference/bks_villegas2010.csv).
Recorded experiment: [results/session1_greedy/](../results/session1_greedy/), including
[summary.md](../results/session1_greedy/summary.md) (cost of every seed, mean, best, std),
`per_instance.csv`, `runs.csv`, the official `results.json` / `report.html`, every solution
file, and the figures in `figures/` (e.g. `gap_to_bks.pdf`, `seed_dispersion.pdf`,
`cost_decomposition.pdf`, `routes_STTRP-50-10-1-c.pdf`).

Note: the run was re-executed on 2026-11-10 when the results layout was introduced
(`results/session1_greedy/`). The costs are identical (the method is deterministic); the
wall-clock times differ by a few milliseconds.

### Observations

- The greedy beats the professor's unranked nearest-neighbour reference on 8/10
  instances. It loses on STTRP-25-10-1-rd (+11.0%) and STTRP-25-5-2-rd (+0.3%), where
  the reference serves everyone from a single satellite and our greedy opens 9 and 5
  satellites respectively. This is the known limitation (main-tour cost ignored during
  clustering) that Session 2 open/close-satellite moves will target.
- The gap to BKS is largest on the random (rd) instances with many satellites. There the
  nearest-satellite rule opens almost every satellite (18/20 on the 100-20 instances).
- Each run takes under 0.01 s, so practically all of the 30 s budget is free for local
  search and the metaheuristic.
