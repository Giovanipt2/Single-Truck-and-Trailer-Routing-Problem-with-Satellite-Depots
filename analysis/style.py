"""Shared visual style for every figure of the report.

Rules (from our data-visualisation checklist):

* colour follows the *entity*, never its rank: the greedy is always blue,
  local search always orange, the metaheuristic always aqua, whatever subset
  of solvers a figure shows;
* unranked reference solvers (e.g. the professor's "Reference nearest") are
  drawn in neutral grey so they never compete with our methods;
* the three categorical hues come from a palette validated for colour-vision
  deficiency (all pairs distinguishable); a fourth+ series takes the next
  fixed slot, never a generated hue;
* one y-axis per panel, recessive hairline grid, text in ink colours (never in
  the series colour), a legend whenever two or more series are shown;
* figures are saved as vector PDF (for LaTeX) and PNG (for the README).
"""

from __future__ import annotations

from pathlib import Path
from typing import Iterable

import matplotlib

matplotlib.use("Agg")  # files only, no window
import matplotlib.pyplot as plt  # noqa: E402

SURFACE = "#fcfcfb"
INK = "#0b0b0b"
INK_SECONDARY = "#52514e"
INK_MUTED = "#8a8984"
GRID = "#e6e5e1"
REFERENCE_GREY = "#a3a29c"

# Validated categorical palette, fixed order (blue, orange, aqua, yellow, magenta, green, violet, red).
CATEGORICAL = ["#2a78d6", "#eb6834", "#1baf7a", "#eda100", "#e87ba4", "#008300", "#6250d6", "#e34948"]

# Fixed slot per method family, matched by keyword in the solver name.
METHOD_SLOTS = (("greedy", 0), ("local", 1), ("metaheur", 2))
METHOD_ORDER = {"greedy": 0, "local": 1, "metaheur": 2}


def apply_style() -> None:
    """Set matplotlib defaults used by every figure."""
    plt.rcParams.update({
        "figure.facecolor": SURFACE, "axes.facecolor": SURFACE, "savefig.facecolor": SURFACE,
        "font.family": "sans-serif", "font.size": 9, "axes.titlesize": 10.5,
        "axes.titleweight": "bold", "axes.titlelocation": "left", "axes.labelsize": 9,
        "axes.labelcolor": INK_SECONDARY, "axes.edgecolor": GRID, "axes.linewidth": 0.8,
        "axes.spines.top": False, "axes.spines.right": False,
        "axes.grid": True, "axes.grid.axis": "y", "grid.color": GRID, "grid.linewidth": 0.8,
        "grid.linestyle": "-", "axes.axisbelow": True,
        "xtick.color": INK_SECONDARY, "ytick.color": INK_SECONDARY,
        "xtick.labelsize": 8, "ytick.labelsize": 8, "xtick.major.size": 0, "ytick.major.size": 0,
        "legend.frameon": False, "legend.fontsize": 8, "text.color": INK,
        "lines.linewidth": 2.0, "lines.markersize": 6, "pdf.fonttype": 42,
    })


def is_reference(solver: str, ranked: bool | None = None) -> bool:
    """True for unranked comparison baselines (drawn in grey)."""
    if ranked is not None and not ranked:
        return True
    return "reference" in solver.lower()


def order_solvers(solvers: Iterable[str]) -> list[str]:
    """Stable order: greedy, local search, metaheuristic, others, then references."""
    def key(name: str) -> tuple:
        lowered = name.lower()
        rank = next((value for word, value in METHOD_ORDER.items() if word in lowered), 3)
        return (is_reference(name), rank, name)
    return sorted(dict.fromkeys(solvers), key=key)


def solver_colors(solvers: Iterable[str], ranked: dict[str, bool] | None = None) -> dict[str, str]:
    """Assign a colour to each solver: method slot by keyword, grey for references.

    Args:
        solvers: Solver names appearing in the figure.
        ranked: Optional ``{solver: include_in_ranking}``; unranked solvers become grey.

    Returns:
        ``{solver: hex colour}``. The same solver always receives the same colour.
    """
    colors: dict[str, str] = {}
    used: set[int] = set()
    pending: list[str] = []
    for solver in order_solvers(solvers):
        if is_reference(solver, (ranked or {}).get(solver)):
            colors[solver] = REFERENCE_GREY
            continue
        lowered = solver.lower()
        slot = next((index for word, index in METHOD_SLOTS if word in lowered), None)
        if slot is None or slot in used:
            pending.append(solver)
        else:
            colors[solver] = CATEGORICAL[slot]
            used.add(slot)
    # The method slots (greedy blue, local search orange, metaheuristic aqua) are never given
    # to another series, even when that method is absent from the figure.
    reserved = {index for _word, index in METHOD_SLOTS}
    free = [index for index in range(len(CATEGORICAL)) if index not in used and index not in reserved]
    for solver, slot in zip(pending, free):
        colors[solver] = CATEGORICAL[slot]
    return colors


def short_solver(solver: str) -> str:
    """Legend label: drop the group prefix (``Group 1 — greedy`` -> ``greedy``)."""
    for prefix in ("Group 1 — ", "Group 1 - ", "Group 1: "):
        if solver.startswith(prefix):
            return solver[len(prefix):]
    return solver


def save(fig: plt.Figure, out_dir: Path | str, name: str,
         formats: Iterable[str] = ("pdf", "png"), dpi: int = 200) -> list[Path]:
    """Save a figure in several formats and close it.

    Returns:
        The written file paths.
    """
    out = Path(out_dir)
    out.mkdir(parents=True, exist_ok=True)
    paths = []
    for extension in formats:
        path = out / f"{name}.{extension}"
        fig.savefig(path, dpi=dpi, bbox_inches="tight")
        paths.append(path)
    plt.close(fig)
    return paths
