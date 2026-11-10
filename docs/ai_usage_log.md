# Use of generative AI — working log

Source material for section 5 of the report ("Use of generative AI", one page). Add a
short entry whenever an AI suggestion is accepted, changed or rejected, and record how
it was checked.

## Tools and models

| Tool | Model | Used by | Purpose |
|---|---|---|---|
| Claude Code (VS Code extension) | Claude Opus 5.5 (`claude-opus-5-5`) | Giovani | repository structure, C++ implementation, test and benchmark scripts, documentation drafts |
| _(add other tools here)_ | | | |

## How outputs were checked

- Every C++ change was compiled with warnings enabled (`-Wall -Wextra -pedantic`) and
  had to pass `make test`. That target runs 173 unit checks plus 189 integration checks,
  and the integration checks score every produced solution with the professor's
  independent scorer.
- `make sanitize` runs the same suite under AddressSanitizer and UBSan.
- Acceptance test chosen by the team before any code was written: the greedy must
  reproduce `examples/toy_solution.json` exactly, with cost 41.54982318546315.
- The AI's numerical claims were checked against the paper (Tables 2 and 5) and
  against the harness's `results.csv`.

## Session 1 log (2026-11-10)

| # | Exchange / suggestion | Decision | Check |
|---|---|---|---|
| 1 | We gave the AI a full specification: problem summary, exact greedy rules (CFRS: nearest satellite → nearest-neighbour trips → nearest-neighbour main tour), interface contract, repository layout. We asked it to plan first and to verify our stated facts. | Team-defined method; AI used as implementer and checker. | — |
| 2 | The AI checked our facts against the professor's code and found divergences: the professor's repo had a newer commit (`af7bcec`, which only adds an interactive lab); the system `python3` was 3.9 (tools need ≥ 3.10); the local repository already existed. | Accepted: pin the submodule at `af7bcec`, use Python 3.14. | Diff between commits inspected (`git diff --stat`). |
| 3 | Before any code, the AI simulated the specified greedy in Python and scored it with the official scorer. Our expectation "the greedy beats the professor's Reference nearest" was **false** on 2 of 10 instances (25-10-1-rd, 25-5-2-rd). | Accepted as a documented limitation; we chose not to change the method in Session 1. | Confirmed later by the C++ solver and the harness. |
| 4 | Our proposed paper-instance correspondence (instance numbers, CFRS, BKS) was verified by the AI against Tables 2 and 5 of the paper. | Accepted (all 10 rows match). | Values copied into `results/bks_villegas2010.csv`. |
| 5 | The AI proposed a root-level Makefile producing `bin/sttrpsd_solver`, a git submodule for the course tools, and two harness configs (POSIX / Windows `.exe`), because it was unsure whether Windows `CreateProcess` adds `.exe` to a path. | Accepted. The submodule was our own choice (no licence in the professor's repo). | Windows not yet tested — **to do by a Windows member**. |
| 6 | The AI suggested a dense node numbering sorted by original id inside each category, so "ties: smallest id" becomes "smallest index", and handling non-ASCII paths/names (`wmain` on Windows, UTF-8 JSON). | Accepted. | Unit tests with shuffled, non-contiguous ids; integration test with `Ω` in paths and in the instance name. |
| 7 | In the edge-case tests, the AI first wrote a wrong expected trip order for `unused_satellite.json`. It noticed the error by recomputing the distances (√2 < 2) before running the tests and fixed the expectation. | Expectation corrected; method unchanged. | Unit test passes; the scorer confirms feasibility. |
| 8 | The AI first estimated the gap to the paper's CFRS at 4–15%; the measured maximum was 18.3%. | Reported value corrected in the docs. | `results/session1_greedy/summary.md`. |

## Session 1 — results pipeline, figures and README (2026-11-10)

| # | Exchange / suggestion | Decision | Check |
|---|---|---|---|
| 9 | We asked whether the course imposes an output folder structure. The AI read the full statement and slides: only the solution JSON format and the submission contents are prescribed. The only folder layout the harness defines is `solutions_dir` (`<instance>/seed_<s>.json`). | Accepted: we store our solutions in that layout so the harness can re-score them. | Statement §4, §6.2, §7.3 and harness code read. |
| 10 | The AI proposed one recorded experiment per stage, `results/<experiment>/`: official harness files plus enriched CSVs (cost per seed, mean, best, std, gap to BKS), traces, environment, solutions and figures. A stdlib `record.py` cross-checks its aggregates against the harness's own summary. | Accepted. We chose to version `results.json` + `report.html`, and to keep one config per experiment (Windows `.exe` derived automatically). | Smoke test in `check_all.py`; the mean, best and std computed by `record.py` equal the harness's. |
| 11 | Figures: the AI kept `scripts/` stdlib-only and put the plots in `analysis/` with a uv-managed venv. Colours follow the method across all figures, from a colour-vision-deficiency-validated palette. The AI first placed legends inside the axes, which hid the greedy's points in the convergence plot; it moved all legends below the plots after looking at the rendered PNGs. | Accepted, after visual review of every figure. | Figures regenerated and inspected; comparison mode tested with a simulated second method. |
| 12 | The solver's stderr time had only 3 decimals, so greedy trace points were all `0.0`. The AI changed the log to 6 decimals (format only, the interface is unchanged). | Accepted. | `make test` passes; `traces.csv` has real times. |

## Contribution of each student

_To be completed by each team member (conceptualisation, overall direction, code,
experiments, analysis, writing), with concrete examples of AI suggestions accepted,
changed or rejected._

| Student | Contributions | AI use (what, how checked) |
|---|---|---|
| Giovani Mambrim Leme | Specified the Session 1 method, interface and acceptance tests; reviewed the AI's plan and decisions (submodule, Python version, branch policy, results layout, figures, README). | Claude Code, see log above |
| Dhruv Gupta | | |
| Yanis Blot | | |
| Abdelbasset el Hamrit | | |
