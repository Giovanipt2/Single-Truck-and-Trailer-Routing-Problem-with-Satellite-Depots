# CLAUDE.md — project conventions for Claude Code

STTRPSD solver (Single Truck and Trailer Routing Problem with Satellite Depots), Group 1,
IMT Mines Alès metaheuristics course. Three sessions: (1) greedy, (2) local search,
(3) metaheuristic. All three methods must stay available through `--method`.

## Commands (run from the repository root)

```bash
git submodule update --init            # course tools in third_party/ (pinned af7bcec)
make                                   # → bin/sttrpsd_solver (.exe on Windows)
make test PYTHON=python3.14            # unit tests + integration vs. official scorer (~15 s)
make sanitize PYTHON=python3.14        # same suite with ASan + UBSan (macOS/Linux)
make bench EXPERIMENT=session3_meta PYTHON=python3.14              # fresh output/<experiment>_<timestamp>/ (~46 min, in series)
make bench EXPERIMENT=session3_meta RECORD=1 PYTHON=python3.14     # + store results/<experiment>/ (FORCE=1 to replace)
make bench EXPERIMENT=session3_budget RECORD=1 PYTHON=python3.14   # comparison mode, ~2 min, deterministic
make record EXPERIMENT=<name> RUN=output/<run> PYTHON=python3.14   # store an earlier run
uv sync && make figures EXPERIMENT=session3_meta                   # figures → results/<experiment>/figures/
                                                                   # (an EXPERIMENT containing "ablation" adds ablation.pdf)
uv run python -m analysis.compare --experiment results/session3_budget --solver "<baseline>" --versus "<challenger>"
make report-assets                                                 # report/figures/*.pdf + report/tables/*.tex from results/
bin/sttrpsd_solver --instance <i> --solution <s> [--method greedy|ls|meta] [--ops main,2opt,relocate,resat]
                   [--perturb paper|sat] [--sampler uniform|pheromone] [--max-daughters N]
python3.14 scripts/sttrpsd_tools.py score --instance <inst.json> --solution <sol.json>
```

Experiments: one harness config per experiment, `configs/<experiment>.json`
(`session1_greedy`, `session2_ls`, `session2_ls_ablation`, `session3_meta` = performance mode,
30 s, seeds 0–2, `session3_budget` = comparison mode, 2500 VND calls, seeds 0–9,
`final_submission` = the submitted method alone, default options). Git tags
`session1-greedy` and `session2-ls` mark the code of Sessions 1 and 2. Every other config pins
its `--method`, so older experiments stay reproducible when the default changes.
Benchmarks run **in series** on an idle machine (the metaheuristic uses the whole budget).
On Windows `bench.py` derives `configs/.<experiment>.windows.json` (gitignored) with `.exe`.

The system `python3` on the main dev Mac is 3.9; the course tools need ≥ 3.10, so use `python3.14`.

## Fixed decisions (do not revisit without a strong reason)

- **C++17, a single executable, no external dependencies.** Our own minimal JSON parser:
  any key order, unknown fields ignored, UTF-8/BOM/`\u` escapes handled.
- Build with `-O2`, **never `-march=native`**. Development also uses the sanitizers.
- Python only for tooling. `scripts/` (tests, benchmark, recording) = **standard library only**,
  Python ≥ 3.10, so the professor can reproduce every table without installing anything.
  Only `analysis/` (report figures) uses third-party packages, in a local `.venv/` managed by
  uv (`pyproject.toml`, `uv.lock`; `requirements.txt` for pip, regenerated with
  `uv export --no-hashes --no-header --no-emit-project --format requirements-txt`).
- Figures: colour follows the method (greedy blue, local search orange, metaheuristic aqua,
  references grey; see `analysis/style.py`), legends below the plot, PDF + PNG.
- One CPU: no threads, no network, no interactive prompt. Read `--time-limit` (never
  hard-code 30 s). Time is measured with `steady_clock` from the first line of `main`.
  `Deadline` = limit − max(0.5 s, 5%).
- Interface: `--instance --solution --seed --time-limit [--method] [--ops] [--perturb]
  [--sampler] [--max-daughters]`. The harness only passes the first four, so the **default
  method must be the one we submit** (currently `meta` with `--perturb paper`: the paper's
  MS-ELS for the whole budget). `--method greedy` and `--method ls` must keep reproducing
  Sessions 1 and 2 exactly. New methods are registered in `cli.cpp::available_methods()` and
  dispatched in `main.cpp::solve()`. `--ops` (ls only) selects local search components;
  `metadata` then records `ops`. `--perturb/--sampler/--max-daughters` are meta only;
  `metadata.config` records the configuration. Tests never rely on the default method
  (they pin `--method`, except one short check that the default is the paper MS-ELS).
- Local search (Session 2, `local_search.cpp`, `main_tour.cpp`; see `report/main.tex`, Section 1):
  VND with **best improvement**, fixed order 2-opt (intra-trip) → relocate → satellite change
  ("resat"); restart at 2-opt after every applied move; stop at a local optimum or the
  deadline; ε = 1e-9·max(1, cost). The main tour is a function of the set S of satellites
  with trips: nearest neighbour + 2-opt/or-opt, cached per sorted S. Deltas are incremental
  (only changed arcs + main_cost(S') − main_cost(S)) and tested against `evaluate()`;
  before writing, an infeasible result or a tracked cost differing from `evaluate()` by
  > 1e-6 relative falls back to the greedy. Swap is deliberately out (time/scope). It is
  deterministic: seeds give identical results.
- Metaheuristic (Session 3, `giant_tour`, `split`, `perturbation`, `satellite_sampler`,
  `meta`; see `report/main.tex`, Section 1): MS-ELS of Villegas et al. (2010) with our VND.
  First mother = ls(greedy) (so never worse than ls); daughters = Concat → Mutate(b) → Split
  → VND with one shared `MainTourCache`; `nc=5, ni=10, bmax=4, bpert=10` (paper, not tuned);
  b resets only when the mother improves (Algorithm 5); restart = VND(Split(Mutate(Concat(best),
  bpert))); stop by `Deadline` (or `--max-daughters`, comparison mode, reproducible). Every new
  mother passes `validate()`; an invalid final result falls back to ls. Split = exact DP,
  O(n·p² + n·b·p), trips grouped by satellite + `main_tour(S)` (no weak splitting).
  Our additions (`--perturb sat`: 1 satellite kick per generation, pull block f ∈ [0.05, 0.10]·n;
  `--sampler pheromone`: MAX-MIN pheromone, ρ=0.1, α=β=1, τ∈[0.05,1]) were NOT significant
  (sign test, p ≥ 0.146) and are not the default. Separate random streams per perturbation:
  m = 0 is exactly the paper's run. Decision rule (fixed beforehand): adopt a more complex
  variant only if it wins the paired sign test with p < 0.05 in comparison mode.
- Reproducibility: our own `Rng` (SplitMix64 + rejection sampling). No
  `std::random_device`, no `std::*_distribution`.
- `evaluate()` (full recomputation) is the source of truth. Incremental move evaluations
  (Session 2+) must be tested against it.
- Before writing, the solver runs `validate()` (same rules as the official scorer). If
  that fails it falls back to `build_trivial()`. Output is written atomically and
  contains only schema fields, original ids and `metadata {method, seed[, ops | config]}`; **never a
  cost field**. One short final line on stderr:
  `method=… status=… cost=%.17g time=%.6fs seed=…`, optionally followed by `key=value`
  fields (ls: `greedy_cost iterations moves=2opt:a,relocate:b,resat:c stop ops`, which
  `scripts/record.py` turns into `runs.csv` columns). Improvement lines
  `trace t=<s> cost=<c>` (→ `traces.csv`) are capped at 1000; stderr must stay well below
  the harness's 64 KiB limit, or the final line is truncated away.
- Explicit distance matrices must be symmetric with a zero diagonal (as in the scorer);
  the 2-opt delta relies on symmetry.
- Dense node indices: depot 0, satellites 1..p, customers p+1..p+n, each category sorted
  by original id, so tie-breaking "smallest id" = "smallest index".
- Professor's repository = git submodule `third_party/imtma-2ia-combinopt2026` @ `af7bcec`.
- README.md update: every time a change is made in the repository, before considering the task completed, is important to check README to see: if what was changed was included in it, it must reflect the updates made.

## Rules of conduct

- Work on `main`; **never commit or push unless explicitly asked**. Nothing is installed
  globally without asking first.
- **Never modify `third_party/`.** Leave `data/` alone unless asked. `original paper/` and
  `project definition/` are local only (ignored by git: copyrighted paper, course material).
- The report lives in `report/` (`main.tex`, `references.bib`, `figures/`, `tables/`,
  compiled on Overleaf with pdfLaTeX). Its figures and tables are generated from
  `results/`, never typed by hand.
- The solver is general: no hard-coded routes or per-instance tables (the BKS table in
  `results/` is for reporting only).
- Do not add local search, metaheuristics, Split or greedy optimisations outside the
  session that asks for them. Explore and plan first, and wait for the user's "ok"
  before implementing.
- Code and comments in English, fully documented (Doxygen-style `/** */` in C++,
  PEP 257 docstrings + type hints in Python). Clarity over micro-optimisation: every
  team member must be able to explain the method orally without notes.
- Work in small steps; run `make test` after each one. Report test failures honestly.
- If a requested decision looks problematic (e.g. could produce infeasible solutions),
  say so clearly instead of silently following it.
- Append short entries to `docs/ai_usage_log.md` for significant suggestions and decisions.
- Every benchmark goes to a new `output/` directory (the harness refuses reuse).
  Record it with `scripts/record.py` into `results/<experiment>/` (never overwrite without
  being asked: `--force`), regenerate figures, and update `docs/experiment_log.md`.
