"""Record one benchmark run of the course harness as a versioned experiment.

The harness writes a fresh ``output/<run>/`` directory (not versioned). This
script turns it into ``results/<experiment>/``, which holds everything the
report needs:

==============================  =================================================
``config.json``                 exact harness configuration used
``results.json``                official harness record (hashes, environment, …)
``report.html``                 official interactive report
``results.csv``                 official flat table, one row per run
``runs.csv``                    one row per run, enriched (BKS, gaps, method, …)
``per_instance.csv``            instance × solver: one cost column per seed,
                                mean/best/worst/std, gaps, runtimes
``leaderboard.csv``             harness ranking
``traces.csv``                  (time, cost) points parsed from the solver's stderr
``environment.json``            machine, Python, compiler, flags, git commits
``summary.md``                  readable tables
``solutions/<solver>/<instance>/seed_<s>.json``
                                every solution file, in the layout of the
                                harness's ``solutions_dir`` option (re-scorable)
==============================  =================================================

Figures are added later in ``figures/`` by ``analysis/make_figures.py``.

Trace format (Sessions 2 and 3): a solver may print short lines
``trace t=<seconds> cost=<value>`` on stderr whenever it improves; the final
line ``method=… status=… cost=… time=…s`` is recorded as the last point.
Extra ``key=value`` fields after ``seed=…`` on that final line (the local
search prints ``greedy_cost``, ``iterations``, ``moves=2opt:a,relocate:b,resat:c``,
``stop`` and ``ops``; the metaheuristic prints ``ls_cost``, ``restarts``,
``daughters``, ``overshoot_ms``, ``config`` and other counters) become columns
of ``runs.csv``.

Usage::

    python3 scripts/record.py --run output/session1_greedy_<stamp> --experiment session1_greedy
    python3 scripts/record.py --run … --experiment … --force    # replace an existing record

Python >= 3.10, standard library only.
"""

from __future__ import annotations

import argparse
import csv
import json
import math
import platform
import re
import shutil
import statistics
import subprocess
import sys
from collections import defaultdict
from datetime import datetime, timezone
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
BKS_FILE = ROOT / "results" / "reference" / "bks_villegas2010.csv"
COURSE_TOOLS = ROOT / "third_party" / "imtma-2ia-combinopt2026"

TRACE_LINE = re.compile(r"^trace t=([0-9.eE+-]+) cost=([0-9.eE+-]+)\s*$")
FINAL_LINE = re.compile(r"^method=(\S+) status=(\S+) cost=([0-9.eE+-]+) time=([0-9.eE+-]+)s")
KEY_VALUE = re.compile(r"(\w+)=(\S+)")

# Local search fields of the final stderr line, as runs.csv columns (empty for the greedy).
# Metaheuristic fields of the final stderr line (empty for greedy and ls).
META_COLUMNS = ["ls_cost", "restarts", "generations", "daughters", "paper", "sat", "kick_fallbacks",
                "close", "open", "same_as_mother",
                "mother_updates", "best_updates", "rejected", "cache", "ms_per_daughter",
                "overshoot_ms", "config"]
SEARCH_COLUMNS = ["greedy_cost", "iterations", "moves_2opt", "moves_relocate", "moves_resat",
                  "stop", "ops"]

RUN_COLUMNS = [
    "solver", "solver_slug", "ranked", "method", "instance", "n", "p", "truck_capacity",
    "geometry", "seed", "status", "cost", "main_cost", "subroute_cost", "reported_cost",
    "seconds", "returncode", "n_satellites_used", "n_subroutes", "bks", "cfrs", "paper_number",
    "gap_bks_pct", "gap_cfrs_pct", "normalized_score", "reference_cost", "baseline_cost",
    "improvement_vs_baseline_pct", *SEARCH_COLUMNS, *META_COLUMNS, "errors",
]


# --------------------------------------------------------------------------- helpers

def slug(text: str) -> str:
    """File-system friendly name, e.g. ``"Group 1 — greedy"`` -> ``"Group_1_greedy"``."""
    return re.sub(r"[^A-Za-z0-9._-]+", "_", text).strip("._") or "item"


def instance_sort_key(name: str) -> tuple:
    """Sort ``STTRP-n-p-Q-type`` by (n, p, Q, type); other names go last, alphabetically."""
    parts = name.split("-")
    try:
        return (0, int(parts[1]), int(parts[2]), int(parts[3]), parts[4])
    except (IndexError, ValueError):
        return (1, 0, 0, 0, name)


def load_bks() -> dict[str, dict[str, str]]:
    """Best-known solutions and CFRS costs of Villegas et al. (2010), keyed by instance."""
    if not BKS_FILE.is_file():
        return {}
    with BKS_FILE.open(encoding="utf-8", newline="") as stream:
        return {row["instance"]: row for row in csv.DictReader(stream)}


def gap_pct(cost: float | None, reference: str | None) -> float | None:
    """Relative gap ``100 * (cost / reference - 1)``, or None if unavailable."""
    if cost is None or not reference:
        return None
    return 100.0 * (cost / float(reference) - 1.0)


def parse_stderr(text: str) -> tuple[list[tuple[float, float]], dict[str, str] | None]:
    """Extract trace points and the final summary line from a solver's stderr."""
    points: list[tuple[float, float]] = []
    final = None
    for line in text.splitlines():
        trace = TRACE_LINE.match(line.strip())
        if trace:
            points.append((float(trace.group(1)), float(trace.group(2))))
            continue
        summary = FINAL_LINE.match(line.strip())
        if summary:
            final = {"method": summary.group(1), "status": summary.group(2),
                     "cost": summary.group(3), "time": summary.group(4)}
            final["extra"] = search_fields(line.strip())
    return points, final


def search_fields(line: str) -> dict[str, str]:
    """Local search and metaheuristic fields of a final stderr line (empty for the greedy).

    ``moves=2opt:7,relocate:6,resat:1`` is split into ``moves_2opt``,
    ``moves_relocate`` and ``moves_resat``; a trailing ``%`` is dropped
    (``same_as_mother=31.2%`` -> ``31.2``).
    """
    fields = dict(KEY_VALUE.findall(line))
    wanted = ("greedy_cost", "iterations", "stop", "ops", *META_COLUMNS)
    extra = {key: fields[key].rstrip("%") for key in wanted if key in fields}
    for item in fields.get("moves", "").split(","):
        if ":" in item:
            name, count = item.split(":", 1)
            extra[f"moves_{name}"] = count
    return extra


def write_csv(path: Path, columns: list[str], rows: list[dict[str, Any]]) -> None:
    """Write rows as CSV; floats keep full precision (repr), None becomes empty."""
    with path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=columns, extrasaction="ignore")
        writer.writeheader()
        for row in rows:
            writer.writerow({key: ("" if value is None else value) for key, value in row.items()})


def command_output(command: list[str]) -> str | None:
    """First line of a command's output, or None if it cannot run or fails."""
    try:
        result = subprocess.run(command, capture_output=True, text=True, timeout=10, check=False)
    except (OSError, subprocess.SubprocessError):
        return None
    if result.returncode != 0:  # e.g. git outside a repository (submitted archive)
        return None
    text = (result.stdout or result.stderr).strip()
    return text.splitlines()[0] if text else None


# --------------------------------------------------------------------------- tables

def build_run_rows(data: dict, run_dir: Path) -> tuple[list[dict], list[dict]]:
    """One enriched row per run, plus the trace points parsed from stderr.

    Args:
        data: Parsed ``results.json`` of the harness.
        run_dir: The harness output directory (to read full stderr logs).

    Returns:
        (run rows, trace rows).
    """
    bks = load_bks()
    ranked = {solver["name"]: solver.get("include_in_ranking", True) for solver in data["solvers"]}
    features = {}
    for item in data["instances"]:
        content = item["data"]
        geometry = (content.get("metadata") or {}).get("geometry", "")
        features[item["name"]] = {"n": len(content["customers"]), "p": len(content["satellites"]),
                                  "truck_capacity": content["truck_capacity"], "geometry": geometry}
    rows, traces = [], []
    for run in data["runs"]:
        name, instance, seed = run["solver"], run["instance"], run["seed"]
        stderr_file = run_dir / run.get("run_directory", "") / "stderr.txt"
        stderr = (stderr_file.read_text(encoding="utf-8", errors="replace")
                  if stderr_file.is_file() else run.get("stderr_excerpt", ""))
        points, final = parse_stderr(stderr)
        metadata = (run.get("solution") or {}).get("metadata") or {}
        feasible = run["status"] == "feasible"
        cost = run["cost"] if feasible else None
        info = bks.get(instance, {})
        rows.append({
            "solver": name, "solver_slug": slug(name), "ranked": ranked.get(name, True),
            "method": metadata.get("method", final["method"] if final else ""),
            "instance": instance, **features.get(instance, {}), "seed": seed,
            "status": run["status"], "cost": cost, "main_cost": run.get("main_cost"),
            "subroute_cost": run.get("subroute_cost"),
            "reported_cost": float(final["cost"]) if final else None,
            "seconds": run.get("seconds"), "returncode": run.get("returncode"),
            "n_satellites_used": run.get("n_satellites_used") if feasible else None,
            "n_subroutes": run.get("n_subroutes") if feasible else None,
            "bks": info.get("bks"), "cfrs": info.get("cfrs"), "paper_number": info.get("paper_number"),
            "gap_bks_pct": gap_pct(cost, info.get("bks")), "gap_cfrs_pct": gap_pct(cost, info.get("cfrs")),
            "normalized_score": run.get("normalized_score"), "reference_cost": run.get("reference_cost"),
            "baseline_cost": run.get("baseline_cost"),
            "improvement_vs_baseline_pct": run.get("improvement_vs_baseline_pct"),
            **{column: (final or {}).get("extra", {}).get(column)
               for column in (*SEARCH_COLUMNS, *META_COLUMNS)},
            "errors": " | ".join(run.get("errors", [])),
        })
        for time_s, value in points:
            traces.append({"solver": name, "instance": instance, "seed": seed,
                           "time_s": time_s, "cost": value, "event": "improvement"})
        if final:
            traces.append({"solver": name, "instance": instance, "seed": seed,
                           "time_s": float(final["time"]), "cost": float(final["cost"]),
                           "event": "final"})
    return rows, traces


def build_instance_rows(run_rows: list[dict], seeds: list[int]) -> list[dict]:
    """Aggregate runs per (solver, instance): one cost column per seed plus statistics."""
    groups: dict[tuple[str, str], list[dict]] = defaultdict(list)
    for row in run_rows:
        groups[(row["solver"], row["instance"])].append(row)
    result = []
    for (solver, instance), rows in sorted(groups.items(),
                                           key=lambda item: (item[0][0], instance_sort_key(item[0][1]))):
        by_seed = {row["seed"]: row for row in rows}
        costs = [row["cost"] for row in rows if row["cost"] is not None]
        gaps = [row["gap_bks_pct"] for row in rows if row["gap_bks_pct"] is not None]
        seconds = [row["seconds"] for row in rows if row["seconds"] is not None]
        first = rows[0]
        entry: dict[str, Any] = {
            "solver": solver, "ranked": first["ranked"], "method": first["method"],
            "instance": instance, "n": first.get("n"), "p": first.get("p"),
            "truck_capacity": first.get("truck_capacity"), "geometry": first.get("geometry"),
            "paper_number": first["paper_number"], "bks": first["bks"], "cfrs": first["cfrs"],
            "feasible_runs": len(costs), "scheduled_runs": len(rows),
        }
        for seed in seeds:
            entry[f"cost_seed{seed}"] = by_seed[seed]["cost"] if seed in by_seed else None
        entry.update({
            "mean_cost": statistics.fmean(costs) if costs else None,
            "best_cost": min(costs) if costs else None,
            "worst_cost": max(costs) if costs else None,
            "std_cost": statistics.pstdev(costs) if costs else None,
            "mean_gap_bks_pct": statistics.fmean(gaps) if gaps else None,
            "best_gap_bks_pct": min(gaps) if gaps else None,
            "gap_cfrs_pct_of_mean": gap_pct(statistics.fmean(costs), first["cfrs"]) if costs else None,
            "mean_seconds": statistics.fmean(seconds) if seconds else None,
            "max_seconds": max(seconds) if seconds else None,
            "mean_satellites": statistics.fmean(r["n_satellites_used"] for r in rows
                                                if r["n_satellites_used"] is not None) if costs else None,
            "mean_trips": statistics.fmean(r["n_subroutes"] for r in rows
                                           if r["n_subroutes"] is not None) if costs else None,
        })
        result.append(entry)
    return result


def cross_check(instance_rows: list[dict], data: dict) -> None:
    """Our aggregates must equal the harness's own ``instance_summary``.

    Raises:
        ValueError: on any mismatch (a bug in this script, never silently ignored).
    """
    official = {(item["solver"], item["instance"]): item for item in data["instance_summary"]}
    for row in instance_rows:
        item = official[(row["solver"], row["instance"])]
        if item["feasible_runs"] != row["feasible_runs"]:
            raise ValueError(f"feasible_runs mismatch for {row['solver']} / {row['instance']}")
        for ours, theirs in (("mean_cost", "mean_cost"), ("best_cost", "best_cost"),
                             ("std_cost", "population_std_cost"), ("mean_seconds", "mean_seconds")):
            a, b = row[ours], item[theirs]
            if (a is None) != (b is None) or (a is not None and not math.isclose(a, b, rel_tol=1e-12,
                                                                                 abs_tol=1e-12)):
                raise ValueError(f"{ours} mismatch for {row['solver']} / {row['instance']}: {a} vs {b}")


# --------------------------------------------------------------------------- summary

def fmt(value: Any, pattern: str = "{:.2f}") -> str:
    """Format a number for Markdown; missing values become an en dash."""
    if value is None or value == "":
        return "–"
    return pattern.format(float(value))


def summary_markdown(experiment: str, data: dict, instance_rows: list[dict]) -> str:
    """Readable Markdown: protocol, leaderboard, one table per solver, comparison table."""
    seeds = data["seeds"]
    environment = data["environment"]
    lines = [f"# Experiment `{experiment}`", "",
             f"- Created (UTC): {data['created_utc']}",
             f"- Protocol: {len(data['instances'])} instances × seeds {seeds}, "
             f"time limit {data['time_limit']:g} s per run (wall clock, start-up included)",
             f"- Platform: {environment['platform']}, Python {environment['python'].split()[0]}",
             f"- Configuration: `config.json` (harness title: “{data['title']}”)", "",
             "## Leaderboard (harness)", "",
             "| Solver | Ranked | Rank | Score | Feasible runs | Mean time (s) |",
             "|---|---|---:|---:|---:|---:|"]
    for row in data["leaderboard"]:
        lines.append(f"| {row['solver']} | {'yes' if row['include_in_ranking'] else 'no'} | "
                     f"{row['rank'] if row['rank'] is not None else '–'} | {fmt(row['score'], '{:.4f}')} | "
                     f"{row['feasible_runs']}/{row['scheduled_runs']} | {fmt(row['mean_seconds'], '{:.3f}')} |")
    lines += ["", "Score = mean over runs of min(1, best ranked cost / own cost); it is relative to the "
                  "solvers of this experiment only.", ""]

    solvers = list(dict.fromkeys(row["solver"] for row in instance_rows))
    seed_headers = " | ".join(f"Seed {seed}" for seed in seeds)
    for solver in solvers:
        rows = [row for row in instance_rows if row["solver"] == solver]
        lines += [f"## {solver}", "",
                  f"| Instance | Feasible | {seed_headers} | Mean | Best | Std | BKS | Gap BKS (mean) "
                  f"| Paper CFRS | Sats | Trips | Mean time (s) | Max time (s) |",
                  "|---|---:|" + "---:|" * len(seeds) + "---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
        for row in rows:
            seed_cells = " | ".join(fmt(row[f"cost_seed{seed}"]) for seed in seeds)
            lines.append(
                f"| {row['instance']} | {row['feasible_runs']}/{row['scheduled_runs']} | {seed_cells} | "
                f"{fmt(row['mean_cost'])} | {fmt(row['best_cost'])} | {fmt(row['std_cost'], '{:.2f}')} | "
                f"{fmt(row['bks'])} | {fmt(row['mean_gap_bks_pct'], '{:+.1f}%')} | {fmt(row['cfrs'])} | "
                f"{fmt(row['mean_satellites'], '{:.1f}')} | {fmt(row['mean_trips'], '{:.1f}')} | "
                f"{fmt(row['mean_seconds'], '{:.3f}')} | {fmt(row['max_seconds'], '{:.3f}')} |")
        gaps = [row["mean_gap_bks_pct"] for row in rows if row["mean_gap_bks_pct"] is not None]
        if gaps:
            lines += ["", f"Average gap to BKS: **{statistics.fmean(gaps):+.2f}%** over {len(gaps)} instances."]
        lines.append("")

    if len(solvers) > 1:
        lines += ["## Mean cost per instance (all solvers)", "",
                  "| Instance | BKS | " + " | ".join(solvers) + " |",
                  "|---|---:|" + "---:|" * len(solvers)]
        table = {(row["solver"], row["instance"]): row for row in instance_rows}
        instances = sorted({row["instance"] for row in instance_rows}, key=instance_sort_key)
        for instance in instances:
            any_row = next(row for row in instance_rows if row["instance"] == instance)
            cells = " | ".join(fmt(table.get((solver, instance), {}).get("mean_cost")) for solver in solvers)
            lines.append(f"| {instance} | {fmt(any_row['bks'])} | {cells} |")
        lines.append("")
    lines += ["BKS and paper CFRS: Villegas et al. (2010), Table 5 (`results/reference/bks_villegas2010.csv`). "
              "Gaps: 100 × (cost / BKS − 1).", ""]
    return "\n".join(lines)


def environment_record(data: dict) -> dict:
    """Harness environment plus build information and git commits."""
    makefile = (ROOT / "Makefile").read_text(encoding="utf-8") if (ROOT / "Makefile").is_file() else ""
    flags = re.search(r"^CXXFLAGS\s*\?=\s*(.+)$", makefile, flags=re.MULTILINE)
    dirty = command_output(["git", "-C", str(ROOT), "status", "--porcelain", "--untracked-files=no"])
    return {
        "recorded_utc": datetime.now(timezone.utc).isoformat(),
        "harness_environment": data["environment"],
        "machine": {"system": platform.system(), "release": platform.release(),
                    "machine": platform.machine(), "processor": platform.processor()},
        "compiler": command_output(["g++", "--version"]),
        "compiler_flags": flags.group(1).strip() if flags else None,
        "repository_commit": command_output(["git", "-C", str(ROOT), "rev-parse", "HEAD"]),
        "repository_has_uncommitted_changes": bool(dirty),
        "course_tools_commit": command_output(["git", "-C", str(COURSE_TOOLS), "rev-parse", "HEAD"]),
        "time_limit": data["time_limit"], "seeds": data["seeds"],
    }


# --------------------------------------------------------------------------- main

def load_run(run_dir: Path) -> dict:
    """Read and sanity-check a harness output directory."""
    for name in ("results.json", "results.csv", "report.html"):
        if not (run_dir / name).is_file():
            raise SystemExit(f"{run_dir} is not a completed harness run (missing {name})")
    return json.loads((run_dir / "results.json").read_text(encoding="utf-8"))


def summarize_run(run_dir: Path, experiment: str = "(not recorded)") -> str:
    """Markdown summary of a harness run without writing anything (used by bench.py)."""
    data = load_run(run_dir)
    run_rows, _ = build_run_rows(data, run_dir)
    instance_rows = build_instance_rows(run_rows, data["seeds"])
    cross_check(instance_rows, data)
    return summary_markdown(experiment, data, instance_rows)


def record(run_dir: Path, experiment_dir: Path, force: bool = False) -> None:
    """Create ``experiment_dir`` from the harness output ``run_dir``.

    Args:
        run_dir: Completed harness output directory (``output/<run>``).
        experiment_dir: Destination, usually ``results/<experiment>``.
        force: Replace an existing record (its ``figures/`` are removed too).

    Raises:
        SystemExit: if the destination exists and ``force`` is False.
        ValueError: if our aggregates disagree with the harness's summary.
    """
    data = load_run(run_dir)
    run_rows, trace_rows = build_run_rows(data, run_dir)
    instance_rows = build_instance_rows(run_rows, data["seeds"])
    cross_check(instance_rows, data)

    if experiment_dir.exists():
        if not force:
            raise SystemExit(f"{experiment_dir} already exists; use --force to replace it")
        shutil.rmtree(experiment_dir)
    experiment_dir.mkdir(parents=True)

    config_path = Path(data["config_path"])
    if config_path.is_file():
        shutil.copyfile(config_path, experiment_dir / "config.json")
    for name in ("results.json", "results.csv", "report.html"):
        shutil.copyfile(run_dir / name, experiment_dir / name)
    write_csv(experiment_dir / "runs.csv", RUN_COLUMNS, run_rows)
    instance_columns = list(instance_rows[0]) if instance_rows else []
    write_csv(experiment_dir / "per_instance.csv", instance_columns, instance_rows)
    leaderboard_columns = list(data["leaderboard"][0]) if data["leaderboard"] else []
    write_csv(experiment_dir / "leaderboard.csv", leaderboard_columns, data["leaderboard"])
    write_csv(experiment_dir / "traces.csv", ["solver", "instance", "seed", "time_s", "cost", "event"],
              trace_rows)
    (experiment_dir / "environment.json").write_text(
        json.dumps(environment_record(data), indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    (experiment_dir / "summary.md").write_text(
        summary_markdown(experiment_dir.name, data, instance_rows) + "\n", encoding="utf-8")

    # Solution files in the harness's `solutions_dir` layout: <instance>/seed_<s>.json.
    copied = 0
    for run in data["runs"]:
        source = run_dir / run.get("run_directory", "") / "solution.json"
        if source.is_file():
            target = (experiment_dir / "solutions" / slug(run["solver"]) / run["instance"] /
                      f"seed_{run['seed']}.json")
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source, target)
            copied += 1
    print(f"Recorded {len(run_rows)} runs ({copied} solution files) in {experiment_dir}")


def main() -> int:
    """Command-line entry point."""
    parser = argparse.ArgumentParser(description="Record a harness run as results/<experiment>/.")
    parser.add_argument("--run", type=Path, required=True, help="harness output directory (output/<run>)")
    parser.add_argument("--experiment", required=True,
                        help="experiment name, e.g. session1_greedy (destination results/<name>)")
    parser.add_argument("--results-dir", type=Path, default=ROOT / "results",
                        help="parent directory of the experiment (default: results/)")
    parser.add_argument("--force", action="store_true", help="replace an existing experiment record")
    args = parser.parse_args()
    if sys.version_info < (3, 10):
        print("warning: Python >= 3.10 is expected", file=sys.stderr)
    record(args.run.resolve(), args.results_dir / args.experiment, force=args.force)
    return 0


if __name__ == "__main__":
    sys.exit(main())
