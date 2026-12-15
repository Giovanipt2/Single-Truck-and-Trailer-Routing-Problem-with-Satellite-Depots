"""Session 3 comparison tables: paper-style results, paired sign test, quality over time.

Three small analyses used in the report:

* :func:`paper_style_table` - best / worst / average cost over the seeds for
  one solver, next to the paper's MS-ELS (Villegas et al. 2010, Table 6);
* :func:`sign_test` - paired comparison of two solvers on every
  (instance, seed) pair, as in the paper's parameter tuning (§4.3): wins,
  ties, losses and the one-sided binomial p-value;
* :func:`gap_over_time` - average gap of the best solution found so far at
  given times, from ``traces.csv`` (how good the search is with less time).

Command line (inside the analysis environment)::

    uv run python -m analysis.compare --experiment results/session3_budget \\
        --solver "Group 1 — metaheuristic (paper MS-ELS)" \\
        --versus "Group 1 — metaheuristic + sat (uniform)"
"""

from __future__ import annotations

import argparse
import math
import sys
from pathlib import Path
from typing import Sequence

import numpy as np
import pandas as pd

from .data import ROOT, feasible, load_runs, load_traces, ordered_instances, short_name

MS_ELS_FILE = ROOT / "results" / "reference" / "ms_els_villegas2010.csv"
TIE_TOLERANCE = 1e-6  # relative cost difference below which two runs tie


def paper_style_table(runs: pd.DataFrame, solver: str) -> pd.DataFrame:
    """Best, worst and average cost over the seeds, with the paper's MS-ELS values.

    Args:
        runs: Tidy run table (``analysis.data.load_runs``).
        solver: Solver name.

    Returns:
        One row per instance: bks, best, worst, average, their gaps (%), the
        number of seeds at the BKS, and the paper's MS-ELS best/worst/average.
    """
    data = feasible(runs)
    data = data[data["solver"] == solver]
    reference = pd.read_csv(MS_ELS_FILE).set_index("instance")
    rows = []
    for instance in ordered_instances(data["instance"]):
        costs = data.loc[data["instance"] == instance, "cost"].astype(float)
        bks = float(data.loc[data["instance"] == instance, "bks"].iloc[0])
        row = {"instance": short_name(instance), "bks": bks, "best": costs.min(), "worst": costs.max(),
               "average": costs.mean(), "seeds": len(costs),
               "at_bks": int((costs <= bks * (1 + 1e-5)).sum())}
        for column in ("best", "worst", "average"):
            row[f"gap_{column}_pct"] = 100 * (row[column] / bks - 1)
        if instance in reference.index:
            for column in ("best", "worst", "average"):
                value = float(reference.loc[instance, f"ms_els_{column}"])
                row[f"paper_{column}"] = value
                row[f"paper_gap_{column}_pct"] = 100 * (value / bks - 1)
        rows.append(row)
    return pd.DataFrame(rows)


def sign_test(runs: pd.DataFrame, baseline: str, challenger: str) -> dict:
    """Paired sign test: is ``challenger`` better than ``baseline``?

    Each (instance, seed) pair is one duel: a win if the challenger is
    cheaper by more than the tie tolerance, a loss if it is more expensive,
    a tie otherwise. Ties are discarded; the one-sided p-value is the
    probability of at least ``wins`` heads in ``wins + losses`` fair coin
    tosses.

    Returns:
        ``{wins, ties, losses, p_value, mean_diff_pct, se_diff_pct, pairs}``,
        where the difference is 100 * (challenger / baseline - 1).
    """
    data = feasible(runs)
    a = data[data["solver"] == baseline].set_index(["instance", "seed"])["cost"].astype(float)
    b = data[data["solver"] == challenger].set_index(["instance", "seed"])["cost"].astype(float)
    a, b = a.align(b, join="inner")
    wins = int((b < a * (1 - TIE_TOLERANCE)).sum())
    losses = int((b > a * (1 + TIE_TOLERANCE)).sum())
    duels = wins + losses
    p_value = (sum(math.comb(duels, k) for k in range(wins, duels + 1)) / 2 ** duels) if duels else 1.0
    diff = 100 * (b / a - 1)
    return {"pairs": len(a), "wins": wins, "ties": len(a) - duels, "losses": losses, "p_value": p_value,
            "mean_diff_pct": float(diff.mean()),
            "se_diff_pct": float(diff.std(ddof=1) / math.sqrt(len(diff))) if len(diff) > 1 else float("nan")}


def gap_over_time(runs: pd.DataFrame, traces: pd.DataFrame, solvers: Sequence[str],
                  times: Sequence[float] = (0.01, 0.1, 1.0, 5.0, 28.5)) -> pd.DataFrame:
    """Average gap (%) of the best-so-far solution at given times.

    The best-so-far cost at time t is the last trace point at or before t (the
    solver prints one when its best improves). A run with no point before t is
    left out at that time.

    Returns:
        One row per solver, one column per time.
    """
    bks = runs.groupby("instance")["bks"].first().astype(float)
    rows = []
    for solver in solvers:
        data = traces[traces["solver"] == solver]
        row = {"solver": solver}
        for t in times:
            gaps = []
            for (instance, _seed), run in data.groupby(["instance", "seed"]):
                before = run[run["time_s"] <= t]
                if not before.empty:
                    gaps.append(100 * (before["cost"].min() / bks[instance] - 1))
            row[f"{t:g} s"] = float(np.mean(gaps)) if gaps else float("nan")
        rows.append(row)
    return pd.DataFrame(rows)


def markdown(frame: pd.DataFrame, digits: int = 2) -> str:
    """Render a DataFrame as a Markdown table (no extra dependency)."""
    def cell(value) -> str:
        return f"{value:.{digits}f}" if isinstance(value, (float, np.floating)) else str(value)
    lines = ["| " + " | ".join(map(str, frame.columns)) + " |", "|" + "---|" * len(frame.columns)]
    lines += ["| " + " | ".join(cell(v) for v in row) + " |" for row in frame.itertuples(index=False)]
    return "\n".join(lines)


def main() -> int:
    """Print the three analyses for one recorded experiment as Markdown."""
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--experiment", type=Path, required=True)
    parser.add_argument("--solver", required=True, help="baseline solver (paper-style table, sign tests)")
    parser.add_argument("--versus", action="append", default=[], help="challenger solver (repeatable)")
    args = parser.parse_args()
    runs = load_runs([args.experiment])
    print(markdown(paper_style_table(runs, args.solver)))
    for challenger in args.versus:
        result = sign_test(runs, args.solver, challenger)
        print(f"\n{challenger} vs {args.solver}: {result}")
    traces = load_traces([args.experiment])
    print()
    print(markdown(gap_over_time(runs, traces, [args.solver, *args.versus]), digits=3))
    return 0


if __name__ == "__main__":
    sys.exit(main())
