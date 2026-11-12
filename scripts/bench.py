"""Run the official benchmark harness for one experiment, in a fresh output directory.

An *experiment* is a named harness configuration ``configs/<experiment>.json``
(``session1_greedy``, ``session2_ls``, ``session2_ls_ablation``; later
``session3_metaheuristic``, ``final_comparison``). This script:

1. creates a new directory ``output/<experiment>_<YYYYmmdd-HHMMSS>/`` (the
   harness refuses to reuse one, so an old solution is never mistaken for a
   new one);
2. on Windows, derives ``configs/.<experiment>.windows.json`` (ignored by git)
   in which ``../bin/<solver>`` becomes ``../bin/<solver>.exe``;
3. runs ``python -m sttrpsd benchmark`` from the course submodule;
4. prints the per-instance summary, and with ``--record`` stores the run as
   ``results/<experiment>/`` (see ``scripts/record.py``).

Usage (build the solver first with ``make``)::

    python3 scripts/bench.py --experiment session1_greedy
    python3 scripts/bench.py --experiment session1_greedy --record [--force]

Python >= 3.10, standard library only.
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from datetime import datetime
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from record import record, summarize_run  # noqa: E402  (sibling module)
from sttrpsd_tools import run_course_tool  # noqa: E402

ROOT = Path(__file__).resolve().parents[1]


def windows_config(config: Path) -> Path:
    """Copy ``config`` next to itself with ``.exe`` appended to our solver executables.

    The copy must stay in the same directory because the harness resolves
    relative paths against the configuration's directory.
    """
    data = json.loads(config.read_text(encoding="utf-8"))
    for solver in data.get("solvers", []):
        command = solver.get("command")
        if command and command[0].startswith("../bin/") and not command[0].endswith(".exe"):
            command[0] += ".exe"
    derived = config.with_name(f".{config.stem}.windows.json")
    derived.write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    return derived


def main() -> int:
    """Run one benchmark campaign, print its summary and optionally record it."""
    parser = argparse.ArgumentParser(description="Run the course benchmark in a fresh directory.")
    parser.add_argument("--experiment", default="session1_greedy",
                        help="experiment name; the config is configs/<experiment>.json")
    parser.add_argument("--config", type=Path, help="explicit configuration (overrides --experiment)")
    parser.add_argument("--record", action="store_true", help="store the run in results/<experiment>/")
    parser.add_argument("--force", action="store_true", help="with --record, replace an existing record")
    args = parser.parse_args()
    if sys.version_info < (3, 10):
        print("warning: the course tools require Python >= 3.10", file=sys.stderr)

    config = (args.config or ROOT / "configs" / f"{args.experiment}.json").resolve()
    if not config.is_file():
        print(f"Configuration not found: {config}", file=sys.stderr)
        return 1
    solver = ROOT / "bin" / ("sttrpsd_solver.exe" if os.name == "nt" else "sttrpsd_solver")
    if not solver.is_file():
        print(f"Solver not found: {solver}. Build it first with `make`.", file=sys.stderr)
        return 1
    if os.name == "nt":
        config = windows_config(config)

    stamp = datetime.now().strftime("%Y%m%d-%H%M%S")
    output = ROOT / "output" / f"{args.experiment}_{stamp}"
    output.parent.mkdir(parents=True, exist_ok=True)
    code = run_course_tool(["benchmark", "--config", str(config), "--output", str(output)])
    if code != 0:
        print(f"Benchmark failed with exit code {code}", file=sys.stderr)
        return code
    print()
    print(summarize_run(output, args.experiment))
    print(f"Harness output: {output}")
    print(f"Interactive report: {output / 'report.html'}")
    if args.record:
        record(output, ROOT / "results" / args.experiment, force=args.force)
    else:
        print(f"To keep it: python3 scripts/record.py --run \"{output}\" --experiment {args.experiment}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
