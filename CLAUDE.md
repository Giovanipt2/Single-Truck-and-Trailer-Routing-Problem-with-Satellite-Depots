# CLAUDE.md — project conventions for Claude Code

STTRPSD solver (Single Truck and Trailer Routing Problem with Satellite Depots), Group 1,
IMT Mines Alès metaheuristics course. Three sessions: (1) greedy, (2) local search,
(3) metaheuristic. All three methods must stay available through `--method`.

## Commands (run from the repository root)

```bash
git submodule update --init            # course tools in third_party/ (pinned af7bcec)
make                                   # → bin/sttrpsd_solver (.exe on Windows)
make test PYTHON=python3.14            # unit tests + integration vs. official scorer
make sanitize PYTHON=python3.14        # same suite with ASan + UBSan (macOS/Linux)
make bench PYTHON=python3.14           # official harness, fresh output/session1_<timestamp>/
python3.14 scripts/summarize.py output/<run>/results.csv --record results/<session>
python3.14 scripts/sttrpsd_tools.py score --instance <inst.json> --solution <sol.json>
```

The system `python3` on the main dev Mac is 3.9; the course tools need ≥ 3.10, so use `python3.14`.

## Fixed decisions (do not revisit without a strong reason)

- **C++17, a single executable, no external dependencies.** Our own minimal JSON parser:
  any key order, unknown fields ignored, UTF-8/BOM/`\u` escapes handled.
- Build with `-O2`, **never `-march=native`**. Development also uses the sanitizers.
- Python only for tooling, **standard library only**, Python ≥ 3.10.
- One CPU: no threads, no network, no interactive prompt. Read `--time-limit` (never
  hard-code 30 s). Time is measured with `steady_clock` from the first line of `main`.
  `Deadline` = limit − max(0.5 s, 5%).
- Interface: `--instance --solution --seed --time-limit [--method]`. The harness only
  passes the first four, so the **default method must be the one we submit** (currently
  `greedy`). New methods are registered in `cli.cpp::available_methods()` and dispatched
  in `main.cpp::solve()`.
- Reproducibility: our own `Rng` (SplitMix64 + rejection sampling). No
  `std::random_device`, no `std::*_distribution`.
- `evaluate()` (full recomputation) is the source of truth. Incremental move evaluations
  (Session 2+) must be tested against it.
- Before writing, the solver runs `validate()` (same rules as the official scorer). If
  that fails it falls back to `build_trivial()`. Output is written atomically and
  contains only schema fields, original ids and `metadata {method, seed}`; **never a
  cost field**. One short line on stderr.
- Dense node indices: depot 0, satellites 1..p, customers p+1..p+n, each category sorted
  by original id, so tie-breaking "smallest id" = "smallest index".
- Professor's repository = git submodule `third_party/imtma-2ia-combinopt2026` @ `af7bcec`.
- README.md update: every time a change is made in the repository, before considering the task completed, is important to check README to see: if what was changed was included in it, it must reflect the updates made.

## Rules of conduct

- Work on `main`; **never commit or push unless explicitly asked**. Nothing is installed
  globally without asking first.
- **Never modify `third_party/`.** Leave `data/`, `original paper/`, `project definition/`
  and `report/` alone unless asked.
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
  Record summaries in `results/<session>/` and update `docs/experiment_log.md`.
