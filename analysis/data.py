"""Loading recorded experiments into tidy pandas DataFrames.

An experiment directory is produced by ``scripts/record.py`` and contains,
among others, ``runs.csv`` (one row per solver × instance × seed) and
``traces.csv`` (time/cost points). Several experiments can be loaded at once
to compare methods recorded separately (e.g. Session 1 vs Session 2).
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Iterable

import pandas as pd

ROOT = Path(__file__).resolve().parents[1]
COURSE_TOOLS = ROOT / "third_party" / "imtma-2ia-combinopt2026"
INSTANCE_DIRS = [COURSE_TOOLS / "instances" / "public", COURSE_TOOLS / "examples", ROOT / "data"]


def instance_sort_key(name: str) -> tuple:
    """Sort ``STTRP-n-p-Q-type`` by (n, p, Q, type); other names go last."""
    parts = str(name).split("-")
    try:
        return (0, int(parts[1]), int(parts[2]), int(parts[3]), parts[4])
    except (IndexError, ValueError):
        return (1, 0, 0, 0, str(name))


def ordered_instances(names: Iterable[str]) -> list[str]:
    """Unique instance names in benchmark order (size, satellites, capacity, type)."""
    return sorted(set(names), key=instance_sort_key)


def short_name(instance: str) -> str:
    """Compact axis label: ``STTRP-25-5-1-rd`` -> ``25-5-1-rd``."""
    return instance[len("STTRP-"):] if instance.startswith("STTRP-") else instance


def _read_csv(experiment_dir: Path, name: str) -> pd.DataFrame:
    path = Path(experiment_dir) / name
    if not path.is_file():
        raise FileNotFoundError(f"{path} not found; record the run first (scripts/record.py)")
    frame = pd.read_csv(path)
    frame.insert(0, "experiment", Path(experiment_dir).name)
    return frame


def _disambiguate(frame: pd.DataFrame) -> pd.DataFrame:
    """If one solver name appears in several experiments, suffix it with the experiment."""
    counts = frame.groupby("solver")["experiment"].nunique()
    repeated = set(counts[counts > 1].index)
    if repeated:
        frame = frame.copy()
        mask = frame["solver"].isin(repeated)
        frame.loc[mask, "solver"] = frame.loc[mask, "solver"] + " [" + frame.loc[mask, "experiment"] + "]"
    return frame


def load_runs(experiment_dirs: Iterable[Path | str]) -> pd.DataFrame:
    """Concatenate ``runs.csv`` of one or more experiments.

    Args:
        experiment_dirs: Directories such as ``results/session1_greedy``.

    Returns:
        One row per run with the columns of ``runs.csv`` plus ``experiment``.
        A solver present in several experiments is renamed ``"<solver> [<experiment>]"``.
    """
    frames = [_read_csv(Path(directory), "runs.csv") for directory in experiment_dirs]
    return _disambiguate(pd.concat(frames, ignore_index=True))


def load_traces(experiment_dirs: Iterable[Path | str]) -> pd.DataFrame:
    """Concatenate ``traces.csv`` (time_s, cost, event per run) of one or more experiments."""
    frames = [_read_csv(Path(directory), "traces.csv") for directory in experiment_dirs]
    return _disambiguate(pd.concat(frames, ignore_index=True))


def feasible(runs: pd.DataFrame) -> pd.DataFrame:
    """Only feasible runs (infeasible runs have no cost)."""
    return runs[runs["status"] == "feasible"]


def find_instance_file(name: str) -> Path:
    """Locate an instance JSON by name in the course instances, examples or ``data/``.

    Raises:
        FileNotFoundError: if no file named ``<name>.json`` exists.
    """
    for directory in INSTANCE_DIRS:
        path = directory / f"{name}.json"
        if path.is_file():
            return path
    raise FileNotFoundError(f"instance {name!r} not found in {[str(d) for d in INSTANCE_DIRS]}")


def load_json(path: Path | str) -> dict:
    """Read a UTF-8 JSON file (instance or solution)."""
    return json.loads(Path(path).read_text(encoding="utf-8-sig"))


def solution_path(experiment_dir: Path | str, solver_slug: str, instance: str, seed: int) -> Path:
    """Path of a recorded solution (layout of the harness ``solutions_dir`` option)."""
    return Path(experiment_dir) / "solutions" / solver_slug / instance / f"seed_{seed}.json"
