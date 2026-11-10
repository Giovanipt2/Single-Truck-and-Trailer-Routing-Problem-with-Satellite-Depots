"""Run the official benchmark harness into a fresh output directory.

The harness refuses to reuse an output directory (so that an old solution is
never mistaken for a new one). This script therefore creates a new directory
``output/<label>_<YYYYmmdd-HHMMSS>`` for each run, chooses the configuration
that matches the operating system (``configs/session1.json`` on macOS/Linux,
``configs/session1_windows.json`` on Windows, whose executable ends in .exe),
runs ``python -m sttrpsd benchmark`` from the course submodule, and prints the
per-instance summary.

Usage (from anywhere; build the solver first with ``make``)::

    python3 scripts/bench.py
    python3 scripts/bench.py --config configs/session1.json --label session1

Produces in the output directory: report.html, results.json, results.csv, runs/.
Python >= 3.10, stdlib only.
"""

from __future__ import annotations

import argparse
import os
import sys
from datetime import datetime
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from summarize import summarize  # noqa: E402  (sibling module)
from sttrpsd_tools import run_course_tool  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]


def default_config() -> Path:
    """Configuration matching this operating system (.exe on Windows)."""
    name = "session1_windows.json" if os.name == "nt" else "session1.json"
    return ROOT / "configs" / name


def main() -> int:
    """Run one benchmark campaign and print its summary."""
    parser = argparse.ArgumentParser(description="Run the course benchmark in a fresh directory.")
    parser.add_argument("--config", type=Path, default=default_config())
    parser.add_argument("--label", default="session1", help="prefix of the output directory name")
    args = parser.parse_args()
    if sys.version_info < (3, 10):
        print("warning: the course tools require Python >= 3.10", file=sys.stderr)

    solver = ROOT / "bin" / ("sttrpsd_solver.exe" if os.name == "nt" else "sttrpsd_solver")
    if not solver.is_file():
        print(f"Solver not found: {solver}. Build it first with `make`.", file=sys.stderr)
        return 1
    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
    output = ROOT / "output" / f"{args.label}_{stamp}"
    output.parent.mkdir(parents=True, exist_ok=True)
    code = run_course_tool(["benchmark", "--config", str(args.config.resolve()),
                            "--output", str(output)])
    if code != 0:
        print(f"Benchmark failed with exit code {code}", file=sys.stderr)
        return code
    print()
    print(summarize(output / "results.csv"))
    print(f"Report: {output / 'report.html'}")
    print(f"To record it: python3 scripts/summarize.py \"{output / 'results.csv'}\" "
          f"--record results/{args.label}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
