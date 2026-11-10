"""Summarize a benchmark ``results.csv`` per instance, with gaps to the paper's BKS.

Reads the flat CSV written by the course harness and the reference values of
Villegas et al. (2010, Table 5) in ``results/bks_villegas2010.csv``, then
prints a Markdown table: feasibility, mean/best cost, dispersion over seeds,
gap to the best-known solution (BKS), the paper's CFRS cost, the unranked
"Reference nearest" cost, and the measured wall-clock time.

Usage::

    python3 scripts/summarize.py output/session1_<timestamp>/results.csv
    python3 scripts/summarize.py output/session1_<timestamp>/results.csv --record results/session1

With ``--record DIR`` the CSV is copied to ``DIR/results.csv`` and the table
is written to ``DIR/summary.md`` (both are versioned). Python >= 3.10, stdlib only.
"""

from __future__ import annotations

import argparse
import csv
import shutil
import statistics
import sys
from collections import defaultdict
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BKS_FILE = ROOT / "results" / "bks_villegas2010.csv"
REFERENCE = "Reference nearest"


def load_bks() -> dict[str, dict[str, str]]:
    """Return the paper's reference values keyed by instance name."""
    with BKS_FILE.open(encoding="utf-8", newline="") as stream:
        return {row["instance"]: row for row in csv.DictReader(stream)}


def load_runs(results_csv: Path) -> dict[tuple[str, str], list[dict[str, str]]]:
    """Group the harness rows by (solver, instance)."""
    groups: dict[tuple[str, str], list[dict[str, str]]] = defaultdict(list)
    with results_csv.open(encoding="utf-8", newline="") as stream:
        for row in csv.DictReader(stream):
            groups[(row["solver"], row["instance"])].append(row)
    return groups


def instance_order(name: str) -> tuple[int, int, int, str]:
    """Sort key STTRP-n-p-Q-type by (n, p, Q, type) instead of alphabetically."""
    parts = name.split("-")
    try:
        return int(parts[1]), int(parts[2]), int(parts[3]), parts[4]
    except (IndexError, ValueError):
        return (10**9, 0, 0, name)


def summarize(results_csv: Path) -> str:
    """Build the Markdown summary for every ranked solver in ``results_csv``.

    Args:
        results_csv: The ``results.csv`` file of one benchmark run.

    Returns:
        Markdown text (one table per ranked solver).
    """
    bks = load_bks()
    groups = load_runs(results_csv)
    solvers = sorted({solver for solver, _ in groups if solver != REFERENCE})
    instances = sorted({instance for _, instance in groups}, key=instance_order)
    try:
        shown = results_csv.resolve().relative_to(ROOT).as_posix()
    except ValueError:
        shown = results_csv.as_posix()
    lines = [f"Source: `{shown}` (benchmark output; not versioned)", ""]
    for solver in solvers:
        lines += [f"### {solver}", "",
                  "| Instance | Paper # | Feasible | Mean cost | Best cost | Std (seeds) | "
                  "BKS | Gap to BKS | Paper CFRS | Gap to CFRS | Reference nearest | Mean time (s) | Max time (s) |",
                  "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
        gaps = []
        for instance in instances:
            rows = groups.get((solver, instance), [])
            costs = [float(row["cost"]) for row in rows if row["status"] == "feasible"]
            seconds = [float(row["seconds"]) for row in rows if row["seconds"]]
            reference_rows = groups.get((REFERENCE, instance), [])
            reference = [float(row["cost"]) for row in reference_rows if row["status"] == "feasible"]
            info = bks.get(instance, {})
            best = min(costs) if costs else None
            gap = (100.0 * (best / float(info["bks"]) - 1.0)) if best and info else None
            gap_cfrs = (100.0 * (best / float(info["cfrs"]) - 1.0)) if best and info else None
            if gap is not None:
                gaps.append(gap)

            def fmt(value: float | None, pattern: str = "{:.2f}") -> str:
                return pattern.format(value) if value is not None else "–"

            lines.append(
                f"| {instance} | {info.get('paper_number', '–')} | {len(costs)}/{len(rows)} | "
                f"{fmt(statistics.fmean(costs) if costs else None)} | {fmt(best)} | "
                f"{fmt(statistics.pstdev(costs) if costs else None, '{:.2g}')} | "
                f"{info.get('bks', '–')} | {fmt(gap, '{:+.1f}%')} | {info.get('cfrs', '–')} | "
                f"{fmt(gap_cfrs, '{:+.1f}%')} | {fmt(min(reference) if reference else None)} | "
                f"{fmt(statistics.fmean(seconds) if seconds else None, '{:.3f}')} | "
                f"{fmt(max(seconds) if seconds else None, '{:.3f}')} |")
        if gaps:
            lines += ["", f"Average gap to BKS over {len(gaps)} instances: "
                          f"{statistics.fmean(gaps):+.1f}%"]
        lines.append("")
    return "\n".join(lines)


def main() -> int:
    """Command-line entry point."""
    parser = argparse.ArgumentParser(description="Summarize a harness results.csv per instance.")
    parser.add_argument("results_csv", type=Path)
    parser.add_argument("--record", type=Path,
                        help="directory where results.csv and summary.md are saved (versioned)")
    args = parser.parse_args()
    if not args.results_csv.is_file():
        print(f"Not found: {args.results_csv}", file=sys.stderr)
        return 1
    text = summarize(args.results_csv)
    print(text)
    if args.record:
        args.record.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(args.results_csv, args.record / "results.csv")
        (args.record / "summary.md").write_text(text + "\n", encoding="utf-8")
        print(f"Recorded in {args.record}/results.csv and {args.record}/summary.md")
    return 0


if __name__ == "__main__":
    sys.exit(main())
