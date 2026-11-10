"""Run the professor's ``python -m sttrpsd`` tools from our repository.

The course tools live in the git submodule
``third_party/imtma-2ia-combinopt2026`` and are not installed. This wrapper
puts that directory on ``PYTHONPATH`` and forwards every argument unchanged,
using the same Python interpreter. Relative paths are interpreted from the
current working directory, exactly as with the original command.

Examples (from the repository root)::

    python3 scripts/sttrpsd_tools.py score --instance third_party/imtma-2ia-combinopt2026/examples/toy.json --solution output/toy.json
    python3 scripts/sttrpsd_tools.py benchmark --config configs/session1_greedy.json --output output/my_new_run
    python3 scripts/sttrpsd_tools.py report --results output/my_new_run/results.json --output output/report.html

Requires Python 3.10 or newer (as the course tools do) and no third-party package.
"""

from __future__ import annotations

import os
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
COURSE_TOOLS = ROOT / "third_party" / "imtma-2ia-combinopt2026"


def course_tools_environment() -> dict[str, str]:
    """Return a copy of the environment with the course tools on PYTHONPATH.

    Raises:
        SystemExit: if the submodule has not been initialised.
    """
    if not (COURSE_TOOLS / "sttrpsd" / "__main__.py").is_file():
        raise SystemExit(
            f"Course tools not found in {COURSE_TOOLS}.\n"
            "Run: git submodule update --init")
    environment = os.environ.copy()
    previous = environment.get("PYTHONPATH")
    environment["PYTHONPATH"] = str(COURSE_TOOLS) + (os.pathsep + previous if previous else "")
    return environment


def run_course_tool(arguments: list[str]) -> int:
    """Run ``python -m sttrpsd <arguments>`` and return its exit code.

    Args:
        arguments: Arguments forwarded verbatim (e.g. ``["score", "--instance", ...]``).

    Returns:
        The tool's process exit code (``score`` uses 2 for an infeasible solution).
    """
    command = [sys.executable, "-m", "sttrpsd", *arguments]
    return subprocess.run(command, env=course_tools_environment(), check=False).returncode


def main() -> int:
    """Command-line entry point: forward ``sys.argv[1:]`` to the course tools."""
    if sys.version_info < (3, 10):
        print(f"warning: the course tools require Python >= 3.10 (this is {sys.version.split()[0]})",
              file=sys.stderr)
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    return run_course_tool(sys.argv[1:])


if __name__ == "__main__":
    sys.exit(main())
