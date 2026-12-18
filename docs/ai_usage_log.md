# Use of generative AI — working log

Source material for section 5 of the report ("Use of generative AI", one page). Add a
short entry whenever an AI suggestion is accepted, changed or rejected, and record how
it was checked.

## Tools and models

| Tool | Model | Used by | Purpose |
|---|---|---|---|
| Claude Code (VS Code extension) | Claude Opus 5.5 (`claude-opus-5-5`) | Giovani | repository structure, C++ implementation, test and benchmark scripts, documentation drafts |
| Claude (chat, claude.ai) | Claude Sonnet 5.5 | Giovani | Session 2 planning (neighbourhood packages, Python prototype, numerical reconstruction of the paper's CFRS); Session 3 planning (MS-ELS architecture, satellite kick, pull block, pheromone sampler, Python prototypes) |
| _(add other tools here)_ | | | |

## How outputs were checked

- Every C++ change was compiled with warnings enabled (`-Wall -Wextra -pedantic`) and
  had to pass `make test`. That target ran 173 unit + 189 integration checks in Session 1
  and 32 103 unit + 571 integration checks at the end of Session 3. The integration
  checks score every produced solution with the professor's independent scorer.
- `make sanitize` runs the same suite under AddressSanitizer and UBSan.
- Acceptance test chosen by the team before any code was written: the greedy must
  reproduce `examples/toy_solution.json` exactly, with cost 41.54982318546315.
- The AI's numerical claims were checked against the paper (Tables 2, 5 and 6) and
  against the harness's `results.csv`.

## Session 1 log (2026-11-10)

| # | Exchange / suggestion | Decision | Check |
|---|---|---|---|
| 1 | We gave the AI a full specification: problem summary, exact greedy rules (CFRS: nearest satellite → nearest-neighbour trips → nearest-neighbour main tour), interface contract, repository layout. We asked it to plan first and to verify our stated facts. | Team-defined method; AI used as implementer and checker. | — |
| 2 | The AI checked our facts against the professor's code and found divergences: the professor's repo had a newer commit (`af7bcec`, which only adds an interactive lab); the system `python3` was 3.9 (tools need ≥ 3.10); the local repository already existed. | Accepted: pin the submodule at `af7bcec`, use Python 3.14. | Diff between commits inspected (`git diff --stat`). |
| 3 | Before any code, the AI simulated the specified greedy in Python and scored it with the official scorer. Our expectation "the greedy beats the professor's Reference nearest" was **false** on 2 of 10 instances (25-10-1-rd, 25-5-2-rd). | Accepted as a documented limitation; we chose not to change the method in Session 1. | Confirmed later by the C++ solver and the harness. |
| 4 | Our proposed paper-instance correspondence (instance numbers, CFRS, BKS) was verified by the AI against Tables 2 and 5 of the paper. | Accepted (all 10 rows match). | Values copied into `results/reference/bks_villegas2010.csv`. |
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

## Session 2 — local search (2026-11-11)

| # | Exchange / suggestion | Decision | Check |
|---|---|---|---|
| 13 | Planning in the Claude **chat**: Claude proposed three neighbourhood packages (small, intermediate, large). | The group chose the intermediate package: 2-opt inside trips, relocate, satellite change of a trip, plus main-tour re-optimisation whenever the set of satellites changes. | — |
| 14 | Swap (exchange of two customers) was considered. | **Excluded**, for time and scope. A Python prototype written by Claude in the chat suggested a negligible gain over the other moves. That prototype was **not** verified independently by the group, and the claim was **not** measured in the C++ solver. | Not measured. |
| 15 | Claude (chat) reconstructed the paper's CFRS numerically: same clustering as our greedy, cheapest insertion for trips and main tour. It matched Table 5 within 0.004 and attributed our ≈ 11 % excess to the main tour (≈ 5.8 %) and the order inside trips (≈ 5.2 %). | Used as a **hypothesis** to test, not as a fact. The reconstruction itself was not verified independently by the group. | The ablation measured −5.46 % (main tour) and −5.25 % (2-opt), consistent with the hypothesis; see `docs/experiment_log.md` for the caveats. |
| 16 | Team decisions given to Claude Code: best improvement, VND in the fixed order 2-opt → relocate → satellite change, incremental deltas verified against `evaluate()`, no randomness, default method `ls`, an `--ops` option for the ablation. | Implemented as specified. | — |
| 17 | While checking our stated facts, Claude Code found several issues:<br>• "VND with 4 neighbourhoods" in the paper is in fact VND**4**, a variant with kmax = **5** neighbourhoods;<br>• `configs/session1_greedy.json` did not pass `--method`, so it would have run the new default;<br>• `check_all.py` assumed the greedy was the default;<br>• long trace logs could exceed the harness's 64 KiB capture and truncate the final summary line;<br>• our loader accepted asymmetric `explicit` matrices, which the 2-opt delta formula does not support (the scorer rejects them). | All corrected: Session 1 config pinned to `--method greedy`; symmetry/diagonal check added to the loader (same rule as the scorer); trace lines capped at 1000. | Paper text re-read; unit tests for the loader; integration checks for the stderr size. |
| 18 | Claude Code's own design choices, approved by the group:<br>• without `main` in `--ops`, the main tour is plain nearest neighbour, so every combination is valid and "+main" isolates its effect;<br>• cache keyed by the sorted list of satellites (`std::map`);<br>• ε = 1e-9·max(1, cost);<br>• ablation recorded as a separate experiment;<br>• greedy and local search in one harness run for the required comparison. | Accepted at plan approval. | — |
| 19 | During implementation, Claude Code dropped its planned "one trace line per millisecond" limit. The descent finishes in a few ms, so that limit kept only ~6 of 113 improvements. | Changed to one line per improvement, capped at 1000 lines (≈ 44 KB). | `check_all.py` checks stderr < 48 KiB and that it ends with the summary line. |
| 20 | Test bugs found and fixed by Claude Code (not solver bugs):<br>• edge-case solutions that did not serve every customer of their instance;<br>• a hand-made 2-opt case with a tie (δ = 0);<br>• an exact-equality check on loads that differ only in the last bits after reordering;<br>• an ad-hoc analysis script that briefly reported "greedy ≠ Session 1" because it mixed the Reference nearest rows. | Tests corrected. The greedy matches Session 1 exactly (difference 0.0), now checked automatically in `check_all.py`. | `make test`, `make sanitize`. |
| 21 | Measured quality of the main-tour heuristic: optimal on 1065/1065 random sets of 1–8 satellites. | Reported as measured; no claim for larger sets. | Unit test with exhaustive enumeration. |
| 22 | Limitations reported rather than "fixed":<br>• the QV = 2000 instances do not exploit the larger truck (identical or worse local optima);<br>• the 100-20 instances keep 16–17 satellites open;<br>• the descent ends after ≤ 13 ms. | No parameter or rule was changed to improve the numbers; these points motivate Session 3. | `docs/experiment_log.md` (Session 2 observations). |

## Session 3 — metaheuristic (2026-11-19)

| # | Exchange / suggestion | Decision | Check |
|---|---|---|---|
| 23 | Planning in the Claude **chat**. Claude proposed:<br>• building the paper's MS-ELS on top of the existing code, perturbing the giant tour (Concat → Mutate → Split, "Stage B");<br>• the satellite kick ("idea 1"), with a pull block to open a satellite;<br>• a pheromone sampler for the kick ("idea 2"). | The group chose to implement Split and the paper's MS-ELS first, with ideas 1 and 2 as additions switched on by options. The chat's Python prototypes were **not** verified independently by the group. | — |
| 24 | Claude Code read the paper's PDF (§3–4, Tables 2–7) to check our stated facts. It found:<br>• the MS-ILS uses `ni = 20` and `nr = 125`, not `ni = 10`;<br>• in Algorithm 5, `b` is **not** reset at restarts (our prompt reset it);<br>• the paper's MS-ELS averages ≈ 0.29 % on our 10 instances. | MS-ILS dropped from scope. `b` follows the paper (team decision). The paper's MS-ELS values were stored in `results/reference/ms_els_villegas2010.csv`. | Values read from the PDF text. |
| 25 | Claude Code's first plan included a hyper-parameter search (`m`, block size, proportional `bpert`), development seeds 100–109 and parallel runs. | **Rejected by the team** as excessive for the project's scope and report. Everything was fixed a priori; runs are in series. | — |
| 26 | Split implemented with `A[l][i]` (cheapest way to stand at satellite `l` after `i` customers) computed once. This gives O(n·p² + n·b·p) instead of the paper's O(n·b·p²), with the same optimum. | Accepted. | Brute force (every cut × every satellite assignment) on 150 tiny instances: equal optima. |
| 27 | After a first 30 s check (paper variant +0.12 % on seed 0, better than the paper), **the team proposed** a fairer comparison: limit the number of VND calls as the paper does, and use 10 seeds as the paper's 10 runs. Claude Code refined it into two modes:<br>• **performance**: 30 s, the submitted configuration;<br>• **comparison**: 2500 VND calls via `--max-daughters`, the paper's budget, deterministic, seeds 0–9.<br>It also proposed choosing the default by a **paired sign test** (as in the paper, §4.3), fixed before running. | Accepted by the team. | Re-runs of recorded comparison runs give identical costs. |
| 28 | Results of the additions. With equal VND calls, our MS-ELS is behind the paper's (0.63 % vs 0.29 %); the likely cause is that our VND is weaker (3 neighbourhoods vs 5). The satellite kick and the pheromone are **not** significantly better (p = 0.146 and 0.180). Reported as a negative result with the kick counters: ~60 % null open kicks, many kicks undone by the VND, ceiling effect. | The default is the paper's MS-ELS (`--method meta --perturb paper`). The additions stay available as options and are documented. | `docs/experiment_log.md`, `results/session3_budget/`, `results/session3_meta/`. |
| 29 | Problems found and fixed by Claude Code along the way:<br>• Session 2 configs relied on the default method, so `--method ls` was pinned;<br>• tests relied on the default, so they now pin `--method` and keep `make test` at ~15 s;<br>• overlapping average labels in a figure;<br>• two imprecise claims in its own draft of the Session 3 method notes (a run count and a speed ratio), corrected before delivery. Those notes were later folded into the report. | Accepted. | `make test`, `make sanitize`. |

## Wrap-up — explanations, repository clean-up and report (2026-11-12 to 2026-11-21)

| # | Exchange / suggestion | Decision | Check |
|---|---|---|---|
| 30 | The team asked for explanations to prepare the oral exchanges (acronyms, the professor's evaluator, the analysis of every result). Claude Code also re-ran the Session 2 benchmark to check it was reproducible. | Used for the team's understanding; no code change. | The re-run gave identical routes and costs for all 240 runs. |
| 31 | The team found the README unclear about the main-tour optimisation versus the intra-trip 2-opt, and about the order of the neighbourhoods. Claude Code explained the two levels (the search explores the trips; the main tour is derived from the set of open satellites). It also ran an unrecorded experiment on the order of the VND neighbourhoods. | README §4.2 rewritten. The order experiment was **not** added to the project, a team decision to keep the scope small; its results were kept for the oral defence only. | — |
| 32 | Final clean-up proposed by Claude Code:<br>• remove the per-session method notes (their content goes into the report);<br>• untrack the copyrighted paper PDF, the course PDFs and `.DS_Store`;<br>• move the README figure taken from another article to `docs/figures/` with its source;<br>• fresh-clone verification. | Accepted, except removing `data/` and `CLAUDE.md`, which the team chose to keep. Claude Code also pointed out that the README figure taken from another article shows a two-echelon problem, not the STTRPSD; the team removed it (the toy figure already explains the problem). | Fresh clone: build, `make test`, `make sanitize`, and a run from an unrelated directory all pass. |
| 33 | Report: Claude Code wrote `analysis/report_assets.py` (`make report-assets`), which generates every figure and table of the report from `results/`, and drafted `report/main.tex` and `references.bib` in the five sections required by the statement. Bibliographic data were taken from the paper's reference list where possible. It also fixed a colour-convention issue (a metaheuristic variant drawn in the greedy's blue when the greedy was absent). | Draft to be reviewed by the team; the contributions in Section 5 are to be written by each student. | Static checks of the LaTeX (environments, labels, citations, files, table column counts); numbers in the text checked against the CSVs. |
| 34 | Final report check: the team wrote the student contributions and the chat model into `report/main.tex`. Claude Code reviewed the new text and compiled the report locally with Tectonic (`report/main.pdf`, 11 pages). | Small fixes accepted: ASCII typography, the greedy-weakness sentence, one overfull line, and a note that the simulated-annealing work in Abdelbasset's contribution lives in the branch `abdelbassete` and is not part of the submitted solver. | Compiled with no overfull boxes and no undefined references or citations; the pages were checked visually. |

## Contribution of each student

_Summary of what each member wrote in Section 5 of the report (`report/main.tex`)._

| Student | Contributions | AI use (what, how checked) |
|---|---|---|
| Giovani Mambrim Leme | Specified the methods and constraints of the three sessions (greedy rules, neighbourhood package and improvement rule, MS-ELS with the satellite kick and pheromone as additions), the interface and the acceptance tests. Reviewed and approved every plan, cut the over-sized Session 3 plan, proposed the paper-comparable protocol (VND-call budget, 10 seeds). Ran and committed the code and results. Developed the main methods, wrote and revised code, drafted the report, and ran and analysed the experiments. | Claude (chat) for planning; Claude Code for implementation. All outputs checked with `make test`, the official scorer and the reviewed plans. |
| Dhruv Gupta | Turned the paper's core routing ideas into a modular pipeline: fast greedy constructor, best-improvement VND with incremental deltas and a cached main tour, feasibility checked at every step. Explored perturbation ideas beyond single local optima (giant-tour mutation, MS-ELS, an ACO-guided hybrid). | |
| Yanis Blot | Focused on understanding the methods well enough to explain them, and on the clarity of the documentation. Studied heuristics vs. metaheuristics and the methods for escaping local minima (ILS, ELS, MS-ELS). Supported implementing the paper's MS-ELS first, keeping the satellite kick and pheromone sampler as options to be compared. | |
| Abdelbasset el Hamrit | Developed a parallel solver line from greedy to local search/VND and then to simulated annealing with ruin & recreate, refined operators (2-opt, relocate, swap, satellite change), a bitmask cache and a multi-seed strategy. This work is kept in the branch `abdelbassete` and is not part of the submitted solver. Added the cluster/satellite diagram to the README (PR #1; later removed). | |
