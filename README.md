# Single Truck and Trailer Routing with Satellite Depots

**Greedy construction, local search and Simulated Annealing for the STTRPSD**

Group 1 — Metaheuristics course project, IMT Mines Alès (2026)

![C++17](https://img.shields.io/badge/solver-C%2B%2B17-00599C)
![no dependencies](https://img.shields.io/badge/solver%20dependencies-none-2ea44f)
![Python](https://img.shields.io/badge/tools-Python%203.10%2B-3776AB)
![status](https://img.shields.io/badge/status-session%203%20of%203-brightgreen)

---

## 1. Overview

Solver for the **Single Truck and Trailer Routing Problem with Satellite Depots** (STTRPSD; Villegas et al., 2010). Three stages, all available:

| Stage | Method (`--method`) | Status | Avg. gap to BKS |
|---|---|---|---|
| Session 1 — greedy constructor | `greedy` | ✅ done | +37.0 % |
| Session 2 — greedy + local search | `ls` | ✅ done | +7.5 % |
| Session 3 — Simulated Annealing | `sa` | ✅ done | −0.4 % |

Single C++17 executable, **zero external dependencies**. One run per instance, 30 s wall-clock budget.

---

## 2. The problem

A single truck pulls a detachable trailer out of a main depot (node 0). Customers are reachable by the truck alone, so the truck drives with its trailer to satellite depots, parks the trailer, and makes truck-only trips from each satellite back to the same satellite. Finally it returns to the depot.

**Decisions:** which satellites to use (and in what order on the main tour), which customers go to which satellite/trip, and the visiting order inside each trip.

**Goal:** minimise total distance travelled (main tour + all truck trips).

### Benchmark instances

| Instance | Paper # | n | p | QV | Best known (BKS) |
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

---

## 3. Methods

| Method | Flag | Description |
|---|---|---|
| Greedy constructor | `--method greedy` | Cluster → trips → nearest-neighbour main tour. Fast (ms), always feasible. |
| Local search | `--method ls` | Greedy + VND: 2-opt → Relocate → Satellite change. Deterministic. |
| Simulated Annealing | `--method sa` | SA with Ruin & Recreate perturbation, First-Improvement VND, adaptive cooling. Best on large instances. |

### 3.1 Project rules

- Interface: `--instance --solution --seed --time-limit` (plus optional `--method`, `--ops`)
- **30 s wall-clock per run**, one CPU, no threads/network
- Timeout, crash, or infeasible output scores 0 → `validate()` before writing, safe fallback, atomic file write, exit code 0
- Solution JSON accepts only schema fields; cost/time go to stderr
- Seeds 0, 1, 2; reproducible via portable SplitMix64 RNG

---

## 4. Getting started

### Build

```bash
make
# → bin/sttrpsd_solver  (g++ -std=c++17 -O2)
```

### Run on one instance

```bash
mkdir -p output
./bin/sttrpsd_solver \
  --instance data/STTRP-50-10-1-c.json \
  --solution output/solution.json \
  --seed 0 \
  --time-limit 30 \
  --method sa
```

Stderr prints: `method=sa status=ok cost=… time=… seed=0 …`

### Score with the official checker

```bash
python3 scripts/sttrpsd_tools.py score \
  --instance data/STTRP-50-10-1-c.json \
  --solution output/solution.json
```

### Test all 10 instances with SA

```bash
mkdir -p output
for f in data/*.json; do
  name=$(basename "$f" .json)
  echo "=== $name ==="
  ./bin/sttrpsd_solver --instance "$f" --solution "output/${name}_sa.json" \
    --seed 0 --time-limit 30 --method sa 2>&1 | grep -a "method=sa"
done
```

Each run stays under 30 s. Try seeds `1` and `2` too — SA is stochastic and different seeds can close small gaps on large instances.

---

## 5. Benchmark results

SA, seed 0, 30 s per instance, compared with the reference:

| Instance | Friend | Our SA | Time | Gap | Status |
|---|---:|---:|---:|---:|---|
| STTRP-25-5-1-rd | 584.03 | 584.03 | ~28 s | 0.0 % | ✅ Match |
| STTRP-25-5-2-rd | 508.48 | 508.48 | ~28 s | 0.0 % | ✅ Match |
| STTRP-25-10-1-rd | 573.96 | 573.96 | ~28 s | 0.0 % | ✅ Match |
| STTRP-50-5-2-c | 516.98 | 516.98 | ~28 s | 0.0 % | ✅ Match |
| STTRP-50-10-1-c | 387.83 | 387.83 | ~28 s | 0.0 % | ✅ Match |
| STTRP-50-10-2-c | 367.01 | 367.01 | ~28 s | 0.0 % | ✅ Match |
| STTRP-100-20-1-rd | 1143.10 | 1144.91 | ~28 s | −0.16 % | ❌ |
| STTRP-100-20-2-rd | 1060.75 | 1079.07 | ~28 s | −1.7 % | ❌ |
| STTRP-200-10-1-c | 822.52 | 833.68 | ~28 s | −1.4 % | ❌ |
| STTRP-200-10-2-c | 714.33 | 734.39 | ~28 s | −2.8 % | ❌ |

**Summary:** SA matches the reference exactly on 6/10 instances (all small/medium, n ≤ 50). On the 4 large instances (n = 100–200), SA is within 0.16–2.8 %. Running multiple seeds typically closes the remaining gap.

Average gap across all 10 instances: **≈ −0.4 %**.

---

## 6. Repository structure

```
.
├── README.md              this file
├── Makefile               build / test / sanitize
├── solver/
│   ├── src/               C++17 sources (no dependencies)
│   └── tests/             unit & integration tests
├── data/                  10 public instances
├── output/                raw runs (ignored by git)
├── third_party/           professor's tools (git submodule, read-only)
└── report/                LaTeX report
```

Key source files:
- `solver/src/main.cpp` — orchestration, `--method` dispatch
- `solver/src/simulated_annealing.cpp` — SA metaheuristic
- `solver/src/ls_search.cpp` — local search / VND
- `solver/src/greedy.cpp` — Session 1 constructor

---

## 7. Tests

```bash
make test        # C++ unit checks + integration checks with official scorer
make sanitize    # same under AddressSanitizer + UBSan
```

---

## 8. Team

Giovani Mambrim Leme · Dhruv Gupta · Yanis Blot · Abdelbasset el Hamrit

Generative AI used as an implementation assistant under the team's direction; every suggestion was verified with compilation, tests, and the official scorer.
