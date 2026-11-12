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

## Session 2 — greedy + local search (2026-11-11)

### Environment

Same machine, OS, compiler, flags, Python and course tools as Session 1 (see above).

- **Protocol.** Unchanged: 10 public instances × seeds {0, 1, 2}, 30 s wall-clock limit
  per run, sequential runs.
- **Repository state.** The runs were made on top of commit `f6bd739` (tag
  `session1-greedy`) with the Session 2 code **not yet committed**, so
  `environment.json` records `f6bd739` as the repository commit.

### Commands

```bash
make && make test PYTHON=python3.14 && make sanitize PYTHON=python3.14   # all pass
make bench EXPERIMENT=session2_ls RECORD=1 PYTHON=python3.14             # results/session2_ls/
make bench EXPERIMENT=session2_ls_ablation RECORD=1 PYTHON=python3.14    # results/session2_ls_ablation/
make figures EXPERIMENT=session2_ls && make figures EXPERIMENT=session2_ls_ablation
```

- `configs/session2_ls.json` runs, in **one** harness run, the Session 1 greedy
  (`--method greedy`, ranked), the submitted default method (greedy + local search,
  no `--method`, ranked) and the professor's Reference nearest (unranked).
- `configs/session2_ls_ablation.json` runs the five cumulative configurations through
  `--ops`.

### Checks

- **Feasibility.** 90/90 runs in `session2_ls` and 150/150 in the ablation, according
  to the official scorer.
- **Seeds.** Seeds 0, 1 and 2 give identical costs (standard deviation 0): the greedy
  and the descent are deterministic.
- **The greedy reproduces Session 1 exactly** (maximum absolute difference 0.0, in both
  experiments).
- **Local search vs greedy.** The local search is never worse than the greedy, and
  every run stops at a local optimum (`stop=local_optimum`).
- **Cost agreement.** The solver's tracked cost equals the scorer's within
  1.8·10⁻¹⁶ relative.
- **Time.** Local search runs take 0.003–0.013 s of wall-clock time, process start-up
  included; greedy runs take 0.003–0.007 s.

### Results: greedy vs greedy + local search (seed 0 = every seed)

| Instance | BKS | Paper CFRS | Greedy | Gap | Greedy + LS | Gap | LS vs CFRS | Moves 2opt/reloc/resat | Sats | Trips | Mean time (s) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| STTRP-25-5-1-rd | 584.03 | 696.73 | 738.72 | +26.5% | 584.03 | +0.0% | -16.2% | 8/6/0 | 4/5 | 4 | 0.004 |
| STTRP-25-5-2-rd | 508.48 | 640.01 | 719.38 | +41.5% | 584.03 | +14.9% | -8.7% | 5/4/0 | 4/5 | 4 | 0.003 |
| STTRP-25-10-1-rd | 573.96 | 789.70 | 872.96 | +52.1% | 580.72 | +1.2% | -26.5% | 7/6/1 | 5/10 | 5 | 0.004 |
| STTRP-50-5-2-c | 516.98 | 574.17 | 621.90 | +20.3% | 560.17 | +8.4% | -2.4% | 10/0/0 | 5/5 | 5 | 0.003 |
| STTRP-50-10-1-c | 387.83 | 471.43 | 490.18 | +26.4% | 396.63 | +2.3% | -15.9% | 15/10/2 | 7/10 | 8 | 0.006 |
| STTRP-50-10-2-c | 367.01 | 460.36 | 484.18 | +31.9% | 405.61 | +10.5% | -11.9% | 15/7/1 | 9/10 | 9 | 0.005 |
| STTRP-100-20-1-rd | 1143.10 | 1392.01 | 1611.68 | +41.0% | 1263.75 | +10.6% | -9.2% | 21/18/1 | 17/20 | 18 | 0.006 |
| STTRP-100-20-2-rd | 1060.75 | 1342.10 | 1527.57 | +44.0% | 1196.98 | +12.8% | -10.8% | 19/14/1 | 16/20 | 16 | 0.006 |
| STTRP-200-10-1-c | 822.52 | 1004.80 | 1188.93 | +44.5% | 870.41 | +5.8% | -13.4% | 57/54/1 | 9/10 | 23 | 0.012 |
| STTRP-200-10-2-c | 714.33 | 878.59 | 1011.86 | +41.7% | 776.60 | +8.7% | -11.6% | 54/39/1 | 9/10 | 14 | 0.013 |
| **Average** | | | | **+37.0%** | | **+7.51%** | **-12.7%** | | | | |

- **Gaps.** Gap = 100 × (cost / BKS − 1). "LS vs CFRS" = 100 × (LS cost / paper CFRS − 1).
- **Comparison with the paper.** The paper's CFRS averages +23.4 % on these 10
  instances, and greedy + local search is better than it on all 10. For reference, the
  paper's CFRS+VND averages +4.70 % over its full 32-instance set (Table 5), so this is
  not a like-for-like comparison.
- **Harness ranking.** It compares only the two ranked solvers of this run, so it is
  not a prediction of the grade. Local search scores 1.000 and the greedy 0.788.
- **Source.** `results/session2_ls/` (`summary.md`, `per_instance.csv`, `runs.csv` with
  the move counts, the official `results.json` / `report.html`, solutions, figures).

### Ablation (`results/session2_ls_ablation/`, gap to BKS in %, every seed identical)

| Configuration (`--ops`) | 25-5-1-rd | 25-5-2-rd | 25-10-1-rd | 50-5-2-c | 50-10-1-c | 50-10-2-c | 100-20-1-rd | 100-20-2-rd | 200-10-1-c | 200-10-2-c | Mean | Mean cost change vs previous row |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| A0 greedy (`--method greedy`) | 26.49 | 41.48 | 52.09 | 20.29 | 26.39 | 31.92 | 40.99 | 44.01 | 44.55 | 41.65 | **36.99** | — |
| A1 + main (`main`) | 22.17 | 36.52 | 40.98 | 13.71 | 25.42 | 30.90 | 27.20 | 29.14 | 35.74 | 31.51 | **29.33** | −5.46 % |
| A2 + 2opt (`main,2opt`) | 18.21 | 24.54 | 34.64 | 8.36 | 20.20 | 25.38 | 23.40 | 23.58 | 28.06 | 18.47 | **22.48** | −5.25 % |
| A3 + relocate (`main,2opt,relocate`) | 0.00 | 14.86 | 12.61 | 8.36 | 14.35 | 20.52 | 12.63 | 15.08 | 6.43 | 8.75 | **11.36** | −8.90 % |
| A4 + resat (all = submitted) | 0.00 | 14.86 | 1.18 | 8.36 | 2.27 | 10.52 | 10.55 | 12.84 | 5.82 | 8.72 | **7.51** | −3.34 % |
| paper CFRS (reference) | 19.30 | 25.87 | 37.59 | 11.06 | 21.56 | 25.44 | 21.77 | 26.52 | 22.16 | 22.99 | **23.43** | |

The last column is the mean over the 10 instances of 100 × (cost of the row / cost of the
previous row − 1). Figure: `results/session2_ls_ablation/figures/ablation.pdf`.

### Hypothesis check (stated before the session)

**Hypothesis.** The paper's CFRS uses the same clustering as our greedy but builds trips
and the main tour by cheapest insertion. From a numerical reconstruction of it (done in
the chat, not verified independently by the group), our greedy is about 11 % more
expensive: ≈ 5.8 % because of the main tour and ≈ 5.2 % because of the order inside the
trips. The prediction was that 2-opt inside trips plus re-optimisation of the main tour
would recover most of this gap.

**Result: confirmed on average, with caveats.**

- **Main-tour re-optimisation** lowers the cost by 5.46 % on average (predicted
  ≈ 5.8 %).
- **2-opt inside trips** lowers it by a further 5.25 % (predicted ≈ 5.2 %).
- **Together** (A2) they reduce the greedy's cost by 10.4 % on average. The paper's
  CFRS is 9.7 % below our greedy on average.
- **A2 vs the paper's CFRS.** A2 reaches a mean gap of 22.5 % against the CFRS's
  23.4 %, and is better on 8 of 10 instances. It is worse on STTRP-100-20-1-rd (23.4 %
  vs 21.8 %) and STTRP-200-10-1-c (28.1 % vs 22.2 %).

**Caveats.**

- 2-opt is not cheapest insertion, so the two decompositions are only analogous.
- The ≈ 5.8 / 5.2 split comes from an unverified reconstruction.
- With 10 instances, the close numerical agreement may partly be a coincidence.

**The larger gains came from the moves the hypothesis did not cover.**

- Relocate removes another 8.9 % on average. It empties trips and closes satellites.
- The satellite change removes 3.3 % on average, and up to 10.6 % per instance. It
  matters most when there are many satellites: on STTRP-25-10-1-rd it takes the gap
  from 12.6 % to 1.2 %, and on STTRP-50-10-1-c from 14.4 % to 2.3 %.

### Observations

- **Over-opening is reduced but not removed.**
  - The descent closes satellites the greedy opened needlessly: 9 → 5 open on
    STTRP-25-10-1-rd, 10 → 7 on STTRP-50-10-1-c, 18 → 16 on STTRP-100-20-2-rd.
  - The random instances with 20 satellites still keep 16–17 open, and their gaps
    (10.6 %, 12.8 %) are among the largest.
- **The larger truck is not exploited.**
  - STTRP-25-5-2-rd (QV = 2000) ends with the same routes as STTRP-25-5-1-rd
    (QV = 1000); two trips are travelled in the opposite direction, at the same cost.
    The cost is 584.03, a gap of +14.9 % against its own BKS.
  - STTRP-50-10-2-c (QV = 2000) ends worse (405.61) than STTRP-50-10-1-c with
    QV = 1000 (396.63), although the latter solution is feasible for both.
  - Moving one customer at a time cannot merge trips when the intermediate steps are
    worse. These are local optima.
- **One instance resists.** STTRP-50-5-2-c is improved only by the main tour and
  2-opt: no relocate or satellite change improves it, and it stays at +8.4 %.
- **Time budget.** The search ends at a local optimum in at most 13 ms. More than
  99.9 % of the 30 s budget is still unused, which is what Session 3 will spend on
  escaping local optima.
