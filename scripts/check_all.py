"""End-to-end checks of the compiled solver against the official scorer.

For every instance (the toy example, the ten public instances and our edge
cases in ``solver/tests/cases``) this script runs the solver as the harness
would, then checks:

* exit code 0, solution file present, no temporary file left behind;
* feasibility according to the professor's independent scorer;
* the cost printed by the solver on stderr equals the scorer's cost
  (relative difference at most 1e-9);
* the toy solution equals ``examples/toy_solution.json`` exactly.

It also runs a small benchmark through the official harness and records it
with ``scripts/record.py`` (smoke test of the results pipeline).

It also checks robustness: paths containing spaces and non-ASCII characters,
a working directory unrelated to the repository, relative paths, replacement
of an existing solution file, identical routes for seeds 0/1/2, and a
nonzero exit code with a message for a missing instance, an invalid
instance, an unknown method or missing arguments.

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

if not (COURSE_TOOLS / "sttrpsd" / "scoring.py").is_file():
    raise SystemExit(f"Course tools not found in {COURSE_TOOLS}. Run: git submodule update --init")
sys.path.insert(0, str(COURSE_TOOLS))
from sttrpsd.model import load_instance  # noqa: E402  (import after sys.path setup)
from sttrpsd.scoring import score_solution  # noqa: E402
from sttrpsd.harness import run_benchmark  # noqa: E402

sys.path.insert(0, str(Path(__file__).resolve().parent))
import record as record_module  # noqa: E402  (sibling script)

COST_PATTERN = re.compile(r"cost=([0-9.eE+-]+)")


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


def check_instance(checker: Checker, solver: Path, source: Path, work: Path,
                   other_cwd: Path) -> dict | None:
    """Solve one instance from an unrelated cwd, through paths with spaces and Ω.

    Returns:
        A summary row (name, internal cost, scorer cost, time) or None on failure.
    """
    input_dir = work / "input data Ω"
    output_dir = work / "run output é" / source.stem
    input_dir.mkdir(parents=True, exist_ok=True)
    output_dir.mkdir(parents=True, exist_ok=True)
    instance_path = input_dir / f"{source.stem} copy.json"
    shutil.copyfile(source, instance_path)
    solution_path = output_dir / "solution file.json"

    process, seconds = run_solver(solver, instance_path, solution_path, cwd=other_cwd)
    label = source.name
    if not checker.check(process.returncode == 0, f"{label}: exit code {process.returncode}: "
                                                  f"{process.stderr.strip()}"):
        return None
    if not checker.check(solution_path.is_file(), f"{label}: solution file missing"):
        return None
    checker.check(not leftover_temporaries(output_dir), f"{label}: temporary file left behind")
    checker.check(process.stderr.count("\n") <= 2, f"{label}: stderr is not short")

    instance = load_instance(instance_path)
    solution = json.loads(solution_path.read_text(encoding="utf-8"))
    result = score_solution(instance, solution)
    if not checker.check(result["feasible"], f"{label}: infeasible: {result['errors']}"):
        return None
    match = COST_PATTERN.search(process.stderr)
    if not checker.check(match is not None, f"{label}: no cost on stderr"):
        return None
    internal = float(match.group(1))
    official = result["cost"]
    relative = abs(internal - official) / max(1.0, abs(official))
    checker.check(relative <= 1e-9, f"{label}: internal cost {internal!r} != scorer {official!r}")
    checker.check(solution.get("metadata", {}).get("method") == "greedy",
                  f"{label}: metadata.method")
    return {"name": instance.name, "internal": internal, "official": official,
            "relative": relative, "seconds": seconds,
            "satellites": result["n_satellites_used"], "trips": result["n_subroutes"]}


def check_toy_exact(checker: Checker, solver: Path, work: Path) -> None:
    """Toy acceptance test, run with RELATIVE paths from the work directory."""
    shutil.copyfile(COURSE_TOOLS / "examples" / "toy.json", work / "toy instance.json")
    process, _ = run_solver(solver, "toy instance.json", "toy solution.json", cwd=work)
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
    process, _ = run_solver(solver, instance_path, work / "toy Ω solution.json", cwd=work)
    checker.check(process.returncode == 0, "unicode name: exit code")
    produced = json.loads((work / "toy Ω solution.json").read_text(encoding="utf-8"))
    checker.check(score_solution(load_instance(instance_path), produced)["feasible"],
                  "unicode name: scorer rejects the solution")


def check_determinism_and_overwrite(checker: Checker, solver: Path, work: Path) -> None:
    """Seeds 0/1/2 give the same routes; an existing solution file is replaced."""
    instance = COURSE_TOOLS / "instances" / "public" / "STTRP-50-10-1-c.json"
    target = work / "same file.json"
    target.write_text("old content that must disappear", encoding="utf-8")
    routes = []
    for seed in (0, 1, 2):
        process, _ = run_solver(solver, instance, target, cwd=work, seed=seed)
        checker.check(process.returncode == 0, f"seed {seed}: exit code")
        produced = json.loads(target.read_text(encoding="utf-8"))  # fails if old content kept
        checker.check(produced["metadata"]["seed"] == seed, f"seed {seed}: metadata.seed")
        routes.append((produced["main_route"], produced["truck_routes"]))
    checker.check(routes[0] == routes[1] == routes[2], "greedy is not deterministic across seeds")
    checker.check(not leftover_temporaries(work), "overwrite: temporary file left behind")
    process, _ = run_solver(solver, instance, target, cwd=work, time_limit="1")
    checker.check(process.returncode == 0, "--time-limit 1: exit code")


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
        "solvers": [{"name": "Group 1 — greedy", "cwd": str(work), "include_in_ranking": True,
                     "command": [str(solver), "--instance", "{instance}", "--solution", "{solution}",
                                 "--seed", "{seed}", "--time-limit", "{time_limit}"]}],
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
        for source in instances:
            row = check_instance(checker, solver, source, work, other_cwd)
            if row is not None:
                rows.append(row)
        check_toy_exact(checker, solver, work / "unrelated cwd")
        check_unicode_name(checker, solver, work)
        check_determinism_and_overwrite(checker, solver, work)
        check_failures(checker, solver, work)
        check_record_pipeline(checker, solver, work)

    print(f"{'instance':30} {'solver cost':>18} {'scorer cost':>18} {'rel diff':>9} "
          f"{'sats':>4} {'trips':>5} {'time s':>7}")
    for row in rows:
        print(f"{row['name'][:30]:30} {row['internal']:18.10f} {row['official']:18.10f} "
              f"{row['relative']:9.1e} {row['satellites']:4d} {row['trips']:5d} {row['seconds']:7.3f}")
    print(f"\nintegration checks: {checker.passed} passed, {len(checker.failed)} failed")
    return 0 if not checker.failed else 1


if __name__ == "__main__":
    sys.exit(main())
