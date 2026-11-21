"""End-to-end checks of the compiled solver against the official scorer.

For every instance (the toy example, the ten public instances and our edge
cases in ``solver/tests/cases``) this script runs the solver as the harness
would, with the default method (``ls``: greedy + local search) and with
``--method greedy``, then checks for both:

* exit code 0, solution file present, no temporary file left behind;
* feasibility according to the professor's independent scorer;
* the cost printed by the solver on stderr equals the scorer's cost
  (relative difference at most 1e-9);
* stderr stays small (< 48 KiB, the harness keeps 64 KiB) and ends with the
  summary line; ``metadata`` records the method (and ``ops`` for ``ls``);
* the local search is never worse than the greedy;
* the greedy reproduces the recorded Session 1 costs
  (``results/session1_greedy/per_instance.csv``);
* the toy greedy solution equals ``examples/toy_solution.json`` exactly.

Deadline checks: ``--time-limit 1`` on a 200-customer instance finishes in
time with a feasible solution, and ``--time-limit 0.5`` (no usable budget once
the safety margin is removed) stops the local search with ``stop=deadline``
and still writes a feasible solution.

Metaheuristic (``--method meta``), kept fast with a daughter limit
(``--max-daughters``) instead of the 30 s clock: feasible, internal cost equal
to the scorer's, never worse than ``ls``, identical output for the same seed,
``metadata.config`` present; and the same deadline checks as above.

It also runs a small benchmark through the official harness and records it
with ``scripts/record.py`` (smoke test of the results pipeline).

It also checks robustness: paths containing spaces and non-ASCII characters,
a working directory unrelated to the repository, relative paths, replacement
of an existing solution file, identical routes for seeds 0/1/2, and a
nonzero exit code with a message for a missing instance, an invalid
instance, an unknown method, an invalid ``--ops`` or missing arguments.

Usage (from anywhere)::

    python3 scripts/check_all.py --solver bin/sttrpsd_solver

Exit code 0 if every check passes, 1 otherwise. Python >= 3.10, stdlib only.
"""

from __future__ import annotations

import argparse
import csv
import json
import re
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
COURSE_TOOLS = ROOT / "third_party" / "imtma-2ia-combinopt2026"
CASES = ROOT / "solver" / "tests" / "cases"
SESSION1 = ROOT / "results" / "session1_greedy" / "per_instance.csv"
ALL_OPS = "main,2opt,relocate,resat"
STDERR_LIMIT = 48 * 1024  # bytes; the harness captures 64 KiB and truncates the end

if not (COURSE_TOOLS / "sttrpsd" / "scoring.py").is_file():
    raise SystemExit(f"Course tools not found in {COURSE_TOOLS}. Run: git submodule update --init")
sys.path.insert(0, str(COURSE_TOOLS))
from sttrpsd.model import load_instance  # noqa: E402  (import after sys.path setup)
from sttrpsd.scoring import score_solution  # noqa: E402
from sttrpsd.harness import run_benchmark  # noqa: E402

sys.path.insert(0, str(Path(__file__).resolve().parent))
import record as record_module  # noqa: E402  (sibling script)

FINAL_LINE = re.compile(r"^method=(\S+) status=(\S+) cost=([0-9.eE+-]+) time=")
STOP_PATTERN = re.compile(r" stop=(\S+)")


class Checker:
    """Collects pass/fail results and prints failures as they happen."""

    def __init__(self) -> None:
        self.passed = 0
        self.failed: list[str] = []

    def check(self, condition: bool, label: str) -> bool:
        """Record one check.

        Args:
            condition: Whether the check passed.
            label: Description printed if it failed.

        Returns:
            The value of ``condition``.
        """
        if condition:
            self.passed += 1
        else:
            self.failed.append(label)
            print(f"FAIL: {label}", file=sys.stderr)
        return condition


def run_solver(solver: Path, instance: Path | str, solution: Path | str, *, cwd: Path,
               seed: int = 0, time_limit: str = "30",
               extra: list[str] | None = None) -> tuple[subprocess.CompletedProcess, float]:
    """Run the solver with the harness's four arguments (no shell).

    Args:
        solver: Absolute path of the executable.
        instance: Instance path (absolute, or relative to ``cwd``).
        solution: Solution path (absolute, or relative to ``cwd``).
        cwd: Working directory of the process.
        seed: Value for ``--seed``.
        time_limit: Value for ``--time-limit``.
        extra: Additional arguments appended at the end.

    Returns:
        The completed process (text output decoded as UTF-8) and its wall time.
    """
    command = [str(solver), "--instance", str(instance), "--solution", str(solution),
               "--seed", str(seed), "--time-limit", time_limit, *(extra or [])]
    started = time.perf_counter()
    process = subprocess.run(command, cwd=cwd, stdin=subprocess.DEVNULL, capture_output=True,
                             text=True, encoding="utf-8", errors="replace", timeout=60)
    return process, time.perf_counter() - started


def leftover_temporaries(directory: Path) -> list[Path]:
    """Return temporary files left next to the solution (should be none)."""
    return [path for path in directory.iterdir() if ".tmp" in path.name]


def final_line(stderr: str) -> re.Match | None:
    """The summary line, which must be the last nonempty line of stderr."""
    lines = [line for line in stderr.splitlines() if line.strip()]
    return FINAL_LINE.match(lines[-1]) if lines else None


def solve_and_score(checker: Checker, solver: Path, instance_path: Path, solution_path: Path,
                    label: str, cwd: Path, method: str | None) -> tuple[float, dict, str] | None:
    """Run one method, score its solution and check the common requirements.

    Args:
        checker: Result collector.
        solver: Solver executable.
        instance_path: Instance file.
        solution_path: Where the solution is written.
        label: Prefix of failure messages.
        cwd: Working directory of the solver process.
        method: ``--method`` value, or None for the default (what the harness runs: meta).

    Returns:
        (scorer cost, scorer result, stderr), or None if the run failed.
    """
    extra = ["--method", method] if method else None
    process, seconds = run_solver(solver, instance_path, solution_path, cwd=cwd, extra=extra)
    if not checker.check(process.returncode == 0, f"{label}: exit code {process.returncode}: "
                                                  f"{process.stderr.strip()[-300:]}"):
        return None
    if not checker.check(solution_path.is_file(), f"{label}: solution file missing"):
        return None
    checker.check(not leftover_temporaries(solution_path.parent), f"{label}: temporary file left behind")
    checker.check(len(process.stderr.encode("utf-8")) < STDERR_LIMIT, f"{label}: stderr too long")
    summary = final_line(process.stderr)
    if not checker.check(summary is not None, f"{label}: stderr does not end with the summary line"):
        return None

    instance = load_instance(instance_path)
    solution = json.loads(solution_path.read_text(encoding="utf-8"))
    result = score_solution(instance, solution)
    if not checker.check(result["feasible"], f"{label}: infeasible: {result['errors']}"):
        return None
    internal, official = float(summary.group(3)), result["cost"]
    relative = abs(internal - official) / max(1.0, abs(official))
    checker.check(relative <= 1e-9, f"{label}: internal cost {internal!r} != scorer {official!r}")
    checker.check(summary.group(2) == "ok", f"{label}: status {summary.group(2)}")
    metadata = solution.get("metadata", {})
    expected = method or "meta"
    checker.check(metadata.get("method") == expected, f"{label}: metadata.method")
    if expected == "ls":
        checker.check(metadata.get("ops") == ALL_OPS, f"{label}: metadata.ops")
    else:
        checker.check("ops" not in metadata, f"{label}: unexpected metadata.ops")
    result["relative"] = relative
    result["seconds"] = seconds
    return official, result, process.stderr


def session1_costs() -> dict[str, float]:
    """Greedy costs recorded in Session 1 (seed 0), by instance name."""
    if not SESSION1.is_file():
        return {}
    with SESSION1.open(encoding="utf-8", newline="") as stream:
        return {row["instance"]: float(row["cost_seed0"]) for row in csv.DictReader(stream)
                if row["solver"] == "Group 1 — greedy"}


def check_instance(checker: Checker, solver: Path, source: Path, work: Path,
                   other_cwd: Path, recorded: dict[str, float]) -> dict | None:
    """Solve one instance (ls and greedy) from an unrelated cwd, through paths with spaces and Ω.

    Returns:
        A summary row (name, costs, moves, time) or None on failure.
    """
    input_dir = work / "input data Ω"
    output_dir = work / "run output é" / source.stem
    input_dir.mkdir(parents=True, exist_ok=True)
    output_dir.mkdir(parents=True, exist_ok=True)
    instance_path = input_dir / f"{source.stem} copy.json"
    shutil.copyfile(source, instance_path)

    greedy = solve_and_score(checker, solver, instance_path, output_dir / "greedy solution.json",
                             f"{source.name} (greedy)", other_cwd, "greedy")
    ls = solve_and_score(checker, solver, instance_path, output_dir / "solution file.json",
                         f"{source.name} (ls)", other_cwd, "ls")
    if greedy is None or ls is None:
        return None
    greedy_cost, _, _ = greedy
    ls_cost, result, stderr = ls
    checker.check(ls_cost <= greedy_cost + 1e-9 * max(1.0, greedy_cost),
                  f"{source.name}: local search ({ls_cost}) worse than greedy ({greedy_cost})")
    name = load_instance(instance_path).name
    if name in recorded:
        checker.check(abs(greedy_cost - recorded[name]) <= 1e-9 * max(1.0, recorded[name]),
                      f"{source.name}: greedy {greedy_cost!r} != Session 1 {recorded[name]!r}")
    stop = STOP_PATTERN.search(stderr)
    checker.check(stop is not None and stop.group(1) == "local_optimum", f"{source.name}: stop reason")
    return {"name": name, "greedy": greedy_cost, "ls": ls_cost, "relative": result["relative"],
            "seconds": result["seconds"], "satellites": result["n_satellites_used"],
            "trips": result["n_subroutes"], "traces": stderr.count("trace t=")}


def check_toy_exact(checker: Checker, solver: Path, work: Path) -> None:
    """Toy acceptance test of the greedy, run with RELATIVE paths from the work directory."""
    shutil.copyfile(COURSE_TOOLS / "examples" / "toy.json", work / "toy instance.json")
    process, _ = run_solver(solver, "toy instance.json", "toy solution.json", cwd=work,
                            extra=["--method", "greedy"])
    checker.check(process.returncode == 0, "toy (relative paths): exit code")
    produced = json.loads((work / "toy solution.json").read_text(encoding="utf-8"))
    expected = json.loads((COURSE_TOOLS / "examples" / "toy_solution.json").read_text(encoding="utf-8"))
    checker.check(produced["main_route"] == expected["main_route"], "toy: main_route differs")
    checker.check(produced["truck_routes"] == expected["truck_routes"], "toy: truck_routes differ")
    checker.check(set(produced) == {"schema_version", "instance", "main_route", "truck_routes",
                                    "metadata"}, "toy: unexpected top-level fields")
    cost = score_solution(load_instance(COURSE_TOOLS / "examples" / "toy.json"), produced)["cost"]
    checker.check(abs(cost - 41.54982318546315) < 1e-12, f"toy: cost {cost!r}")


def check_unicode_name(checker: Checker, solver: Path, work: Path) -> None:
    """The instance name (here with Ω and a quote) must be copied verbatim."""
    data = json.loads((COURSE_TOOLS / "examples" / "toy.json").read_text(encoding="utf-8"))
    data["name"] = 'toy Ω "quoted"'
    instance_path = work / "toy Ω.json"
    instance_path.write_text(json.dumps(data, ensure_ascii=False), encoding="utf-8")
    process, _ = run_solver(solver, instance_path, work / "toy Ω solution.json", cwd=work,
                            extra=["--method", "ls"])
    checker.check(process.returncode == 0, "unicode name: exit code")
    produced = json.loads((work / "toy Ω solution.json").read_text(encoding="utf-8"))
    checker.check(score_solution(load_instance(instance_path), produced)["feasible"],
                  "unicode name: scorer rejects the solution")


def check_determinism_and_overwrite(checker: Checker, solver: Path, work: Path) -> None:
    """Local search: seeds 0/1/2 give the same routes; an existing solution file is replaced."""
    instance = COURSE_TOOLS / "instances" / "public" / "STTRP-50-10-1-c.json"
    target = work / "same file.json"
    target.write_text("old content that must disappear", encoding="utf-8")
    routes = []
    for seed in (0, 1, 2):
        process, _ = run_solver(solver, instance, target, cwd=work, seed=seed, extra=["--method", "ls"])
        checker.check(process.returncode == 0, f"seed {seed}: exit code")
        produced = json.loads(target.read_text(encoding="utf-8"))  # fails if old content kept
        checker.check(produced["metadata"]["seed"] == seed, f"seed {seed}: metadata.seed")
        routes.append((produced["main_route"], produced["truck_routes"]))
    checker.check(routes[0] == routes[1] == routes[2], "local search is not deterministic across seeds")
    checker.check(not leftover_temporaries(work), "overwrite: temporary file left behind")


def check_default_method(checker: Checker, solver: Path, work: Path) -> None:
    """The default (no --method, as the harness runs it) is the paper MS-ELS, stopped by the clock."""
    toy = COURSE_TOOLS / "examples" / "toy.json"
    target = work / "default method.json"
    process, seconds = run_solver(solver, toy, target, cwd=work, time_limit="1")
    if not checker.check(process.returncode == 0, "default method: exit code"):
        return
    checker.check(seconds < 1.0, f"default method: took {seconds:.3f} s")
    solution = json.loads(target.read_text(encoding="utf-8"))
    metadata = solution.get("metadata", {})
    checker.check(metadata.get("method") == "meta", "default method: metadata.method is not meta")
    checker.check(metadata.get("config", "").startswith("perturb=paper,"), "default method: not the paper MS-ELS")
    checker.check(score_solution(load_instance(toy), solution)["feasible"], "default method: infeasible")


def check_deadline(checker: Checker, solver: Path, work: Path) -> None:
    """Default method under short time limits: exit 0, feasible, on time, stop=deadline."""
    source = COURSE_TOOLS / "instances" / "public" / "STTRP-200-10-1-c.json"
    instance = load_instance(source)
    for limit, expected_stop in (("1", "deadline"), ("0.5", "deadline")):
        target = work / f"deadline {limit}.json"
        process, seconds = run_solver(solver, source, target, cwd=work, time_limit=limit)
        label = f"--time-limit {limit}"
        if not checker.check(process.returncode == 0, f"{label}: exit code"):
            continue
        checker.check(seconds < float(limit), f"{label}: took {seconds:.3f} s")
        solution = json.loads(target.read_text(encoding="utf-8"))
        checker.check(score_solution(instance, solution)["feasible"], f"{label}: infeasible")
        stop = STOP_PATTERN.search(process.stderr)
        if expected_stop:
            checker.check(stop is not None and stop.group(1) == expected_stop,
                          f"{label}: expected stop={expected_stop}")


def check_meta(checker: Checker, solver: Path, work: Path) -> None:
    """Metaheuristic: reproducible with --max-daughters, feasible, never worse than ls, on time."""
    for name, perturb in (("STTRP-25-5-2-rd", "paper"), ("STTRP-100-20-1-rd", "paper"),
                          ("STTRP-200-10-2-c", "paper"), ("STTRP-100-20-2-rd", "sat"),
                          ("STTRP-200-10-1-c", "pheromone")):
        source = COURSE_TOOLS / "instances" / "public" / f"{name}.json"
        instance = load_instance(source)
        process, _ = run_solver(solver, source, work / "ls.json", cwd=work, extra=["--method", "ls"])
        ls_cost = score_solution(instance, json.loads((work / "ls.json").read_text(encoding="utf-8")))["cost"]
        routes = []
        for attempt in range(2):
            target = work / f"meta {attempt}.json"
            process, _ = run_solver(solver, source, target, cwd=work, seed=4,
                                    extra=["--method", "meta", "--max-daughters", "60",
                                           *(["--perturb", "sat", "--sampler", "pheromone"] if perturb == "pheromone"
                                             else ["--perturb", perturb])])
            label = f"{name} (meta, {perturb})"
            if not checker.check(process.returncode == 0, f"{label}: exit code {process.returncode}"):
                return
            summary = final_line(process.stderr)
            checker.check(summary is not None, f"{label}: stderr does not end with the summary line")
            checker.check(len(process.stderr.encode("utf-8")) < STDERR_LIMIT, f"{label}: stderr too long")
            solution = json.loads(target.read_text(encoding="utf-8"))
            result = score_solution(instance, solution)
            if not checker.check(result["feasible"], f"{label}: infeasible {result['errors']}"):
                return
            if summary is not None:
                internal = float(summary.group(3))
                checker.check(abs(internal - result["cost"]) <= 1e-9 * result["cost"], f"{label}: internal cost")
            checker.check(result["cost"] <= ls_cost * (1 + 1e-12), f"{label}: worse than ls")
            metadata = solution.get("metadata", {})
            checker.check(metadata.get("method") == "meta" and "perturb=" in metadata.get("config", ""),
                          f"{label}: metadata")
            routes.append((solution["main_route"], solution["truck_routes"]))
        checker.check(routes[0] == routes[1], f"{name}: meta not reproducible with --max-daughters")
    source = COURSE_TOOLS / "instances" / "public" / "STTRP-200-10-1-c.json"
    instance = load_instance(source)
    for limit in ("1", "0.5"):
        target = work / f"meta deadline {limit}.json"
        process, seconds = run_solver(solver, source, target, cwd=work, time_limit=limit, extra=["--method", "meta"])
        label = f"meta --time-limit {limit}"
        if not checker.check(process.returncode == 0, f"{label}: exit code"):
            continue
        checker.check(seconds < float(limit), f"{label}: took {seconds:.3f} s")
        checker.check(score_solution(instance, json.loads(target.read_text(encoding="utf-8")))["feasible"],
                      f"{label}: infeasible")
        stop = STOP_PATTERN.search(process.stderr)
        checker.check(stop is not None and stop.group(1) == "deadline", f"{label}: expected stop=deadline")


def check_failures(checker: Checker, solver: Path, work: Path) -> None:
    """Invalid inputs must give a nonzero exit code and a message on stderr."""
    bad = work / "bad instance.json"
    bad.write_text('{"schema_version": 1, "name": "broken"', encoding="utf-8")
    cases = {
        "missing instance": [str(work / "nope.json"), str(work / "s1.json")],
        "invalid JSON": [str(bad), str(work / "s2.json")],
    }
    for label, (instance, solution) in cases.items():
        process, _ = run_solver(solver, instance, solution, cwd=work)
        checker.check(process.returncode != 0 and process.stderr.strip() != "",
                      f"{label}: expected nonzero exit and a message")
        checker.check(not Path(solution).exists(), f"{label}: a solution was written")
    toy = COURSE_TOOLS / "examples" / "toy.json"
    process, _ = run_solver(solver, toy, work / "s3.json", cwd=work, extra=["--method", "magic"])
    checker.check(process.returncode == 2, "unknown method: expected exit code 2")
    for ops in (["--method", "greedy", "--ops", "main"], ["--ops", "swap"], ["--ops", ""]):
        process, _ = run_solver(solver, toy, work / "s4.json", cwd=work, extra=ops)
        checker.check(process.returncode == 2 and not (work / "s4.json").exists(),
                      f"{' '.join(ops)}: expected exit code 2 and no solution")
    for meta in (["--method", "ls", "--perturb", "paper"], ["--method", "greedy", "--max-daughters", "5"],
                 ["--method", "meta", "--perturb", "magic"], ["--method", "meta", "--max-daughters", "-1"],
                 ["--method", "meta", "--sampler", "uniform"],
                 ["--method", "meta", "--perturb", "sat", "--sampler", "magic"]):
        process, _ = run_solver(solver, toy, work / "s5.json", cwd=work, extra=meta)
        checker.check(process.returncode == 2 and not (work / "s5.json").exists(),
                      f"{' '.join(meta)}: expected exit code 2 and no solution")
    process = subprocess.run([str(solver), "--instance", str(toy)], capture_output=True, text=True,
                             encoding="utf-8", errors="replace", stdin=subprocess.DEVNULL)
    checker.check(process.returncode == 2, "missing --solution: expected exit code 2")


def check_record_pipeline(checker: Checker, solver: Path, work: Path) -> None:
    """Run a 2-instance × 2-seed benchmark with the official harness and record it."""
    config = work / "configs" / "smoke config.json"
    config.parent.mkdir()
    config.write_text(json.dumps({
        "schema_version": 1, "title": "record smoke test",
        "instances": [str(COURSE_TOOLS / "examples" / "toy.json"),
                      str(COURSE_TOOLS / "instances" / "public" / "STTRP-25-5-1-rd.json")],
        "seeds": [0, 1], "time_limit": 30,
        "solvers": [{"name": "Group 1 — local search", "cwd": str(work), "include_in_ranking": True,
                     "command": [str(solver), "--instance", "{instance}", "--solution", "{solution}",
                                 "--seed", "{seed}", "--time-limit", "{time_limit}", "--method", "ls"]}],
    }), encoding="utf-8")
    run_dir = work / "harness output"
    run_benchmark(config, run_dir)
    destination = work / "results" / "smoke"
    record_module.record(run_dir, destination)
    expected = ["config.json", "results.json", "report.html", "results.csv", "runs.csv",
                "per_instance.csv", "leaderboard.csv", "traces.csv", "environment.json", "summary.md"]
    for name in expected:
        checker.check((destination / name).is_file(), f"record: {name} missing")
    solutions = list((destination / "solutions").rglob("seed_*.json"))
    checker.check(len(solutions) == 4, f"record: expected 4 solution files, found {len(solutions)}")
    with (destination / "per_instance.csv").open(encoding="utf-8", newline="") as stream:
        rows = {row["instance"]: row for row in csv.DictReader(stream)}
    row = rows.get("STTRP-25-5-1-rd", {})
    seeds = [float(row.get("cost_seed0") or "nan"), float(row.get("cost_seed1") or "nan")]
    checker.check(abs(float(row.get("mean_cost") or "nan") - sum(seeds) / 2) < 1e-9,
                  "record: mean_cost is not the mean of the seeds")
    gap = 100.0 * (seeds[0] / 584.03 - 1.0)
    checker.check(abs(float(row.get("mean_gap_bks_pct") or "nan") - gap) < 1e-9,
                  "record: gap to BKS")
    with (destination / "traces.csv").open(encoding="utf-8", newline="") as stream:
        finals = [line for line in csv.DictReader(stream) if line["event"] == "final"]
    checker.check(len(finals) == 4, "record: one final trace point per run expected")
    with (destination / "runs.csv").open(encoding="utf-8", newline="") as stream:
        runs = list(csv.DictReader(stream))
    checker.check(all(run["stop"] == "local_optimum" and run["ops"] == ALL_OPS and run["moves_2opt"] != ""
                      for run in runs), "record: local search columns missing in runs.csv")
    try:
        record_module.record(run_dir, destination)
        checker.check(False, "record: existing experiment overwritten without --force")
    except SystemExit:
        checker.check(True, "")


def main() -> int:
    """Run all checks and print a summary table."""
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--solver", type=Path, default=ROOT / "bin" / "sttrpsd_solver",
                        help="solver executable (default: bin/sttrpsd_solver)")
    args = parser.parse_args()
    solver = args.solver.resolve()
    if not solver.is_file() and solver.with_suffix(".exe").is_file():
        solver = solver.with_suffix(".exe")
    if not solver.is_file():
        print(f"Solver not found: {solver}. Build it with `make`.", file=sys.stderr)
        return 1
    if sys.version_info < (3, 10):
        print("warning: the course tools require Python >= 3.10", file=sys.stderr)

    instances = ([COURSE_TOOLS / "examples" / "toy.json"]
                 + sorted((COURSE_TOOLS / "instances" / "public").glob("*.json"))
                 + sorted(CASES.glob("*.json")))
    checker = Checker()
    rows = []
    with tempfile.TemporaryDirectory(prefix="sttrpsd check Ω ") as directory:
        work = Path(directory)
        other_cwd = work / "unrelated cwd"
        other_cwd.mkdir()
        recorded = session1_costs()
        checker.check(len(recorded) == 10, "Session 1 greedy costs not found in results/")
        for source in instances:
            row = check_instance(checker, solver, source, work, other_cwd, recorded)
            if row is not None:
                rows.append(row)
        check_toy_exact(checker, solver, work / "unrelated cwd")
        check_unicode_name(checker, solver, work)
        check_determinism_and_overwrite(checker, solver, work)
        check_default_method(checker, solver, work)
        check_deadline(checker, solver, work)
        check_meta(checker, solver, work)
        check_failures(checker, solver, work)
        check_record_pipeline(checker, solver, work)

    print(f"{'instance':30} {'greedy cost':>14} {'ls cost':>14} {'gain %':>7} {'rel diff':>9} "
          f"{'sats':>4} {'trips':>5} {'traces':>6} {'time s':>7}")
    for row in rows:
        gain = 100.0 * (1.0 - row["ls"] / row["greedy"])
        print(f"{row['name'][:30]:30} {row['greedy']:14.6f} {row['ls']:14.6f} {gain:7.2f} "
              f"{row['relative']:9.1e} {row['satellites']:4d} {row['trips']:5d} {row['traces']:6d} "
              f"{row['seconds']:7.3f}")
    print(f"\nintegration checks: {checker.passed} passed, {len(checker.failed)} failed")
    return 0 if not checker.failed else 1


if __name__ == "__main__":
    sys.exit(main())
