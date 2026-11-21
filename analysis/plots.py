"""Plotting functions for the report (one figure per function).

Every *results* function takes the tidy run table returned by
:func:`analysis.data.load_runs` (one row per solver × instance × seed, with
``cost, main_cost, subroute_cost, seconds, n_satellites_used, n_subroutes, p,
bks, cfrs, gap_bks_pct, ranked``) and the same optional arguments:

* ``solvers``   – subset/order of solvers to draw (default: all, in method order);
* ``instances`` – subset/order of instances (default: benchmark order n, p, Q, type);
* ``title``     – figure title (a sensible default is used).

Each function returns a ``matplotlib.figure.Figure``; save it with
:func:`analysis.style.save`. Because colours follow the solver (see
``style.solver_colors``), the same function works for one method (Session 1)
or for the final three-method comparison.
"""

from __future__ import annotations

from typing import Sequence

import matplotlib
import matplotlib.ticker
import matplotlib.pyplot as plt
import numpy as np
import pandas as pd
from matplotlib.lines import Line2D
from matplotlib.patches import Patch

from .data import feasible, ordered_instances, short_name
from .style import (GRID, INK, INK_MUTED, INK_SECONDARY, SURFACE, CATEGORICAL, apply_style,
                    order_solvers, short_solver, solver_colors)

apply_style()


# ----------------------------------------------------------------------------- helpers

def _select(runs: pd.DataFrame, solvers: Sequence[str] | None,
            instances: Sequence[str] | None) -> tuple[pd.DataFrame, list[str], list[str], dict[str, str]]:
    """Filter runs and return (runs, solver order, instance order, colours)."""
    data = runs.copy()
    if solvers is not None:
        data = data[data["solver"].isin(solvers)]
    if instances is not None:
        data = data[data["instance"].isin(instances)]
    solver_list = list(solvers) if solvers is not None else order_solvers(data["solver"].unique())
    instance_list = list(instances) if instances is not None else ordered_instances(data["instance"])
    ranked = data.groupby("solver")["ranked"].first().to_dict() if "ranked" in data else None
    return data, solver_list, instance_list, solver_colors(solver_list, ranked)


def _offsets(count: int, group_width: float = 0.8) -> tuple[np.ndarray, float]:
    """Centred x offsets and bar width for ``count`` bars inside one group."""
    width = min(group_width / max(count, 1), 0.28)
    return (np.arange(count) - (count - 1) / 2) * width, width


def _instance_axis(ax: plt.Axes, instances: list[str], extra: Sequence[str] = ()) -> None:
    labels = [short_name(name) for name in instances] + list(extra)
    ax.set_xticks(range(len(labels)))
    ax.set_xticklabels(labels, rotation=30, ha="right")
    ax.set_xlim(-0.6, len(labels) - 0.4)
    ax.set_xlabel("Instance (n-p-QV/1000-type)")


def _legend(ax: plt.Axes, solvers: list[str], colors: dict[str, str], extra: Sequence = (),
            marker: str | None = None) -> None:
    """Legend with one entry per solver (always shown for two or more entries)."""
    handles = [(Line2D([], [], color=colors[s], marker=marker, linestyle="none", markersize=7)
                if marker else Patch(facecolor=colors[s], edgecolor=SURFACE)) for s in solvers]
    labels = [short_solver(s) for s in solvers]
    for handle, label in extra:
        handles.append(handle)
        labels.append(label)
    if len(handles) >= 2:
        # Below the plot area, so it can never hide data points.
        ax.figure.legend(handles, labels, loc="outside lower center", ncols=min(len(handles), 4))


def _new_figure(width: float = 8.0, height: float = 3.6) -> tuple[plt.Figure, plt.Axes]:
    fig, ax = plt.subplots(figsize=(width, height), layout="constrained")
    return fig, ax


def _headroom(ax: plt.Axes, factor: float = 1.06) -> None:
    """Leave a little space above the data (for value annotations)."""
    low, high = ax.get_ylim()
    ax.set_ylim(low, low + (high - low) * factor)


# ----------------------------------------------------------------------------- results plots

def plot_cost_by_instance(runs: pd.DataFrame, *, solvers: Sequence[str] | None = None,
                          instances: Sequence[str] | None = None, show_bks: bool = True,
                          title: str | None = None) -> plt.Figure:
    """Mean total cost per instance and solver, min–max over seeds, BKS marked.

    Bars: mean over seeds; whiskers: best and worst seed; black tick: best-known
    solution from the literature (when available).
    """
    data, solver_list, instance_list, colors = _select(feasible(runs), solvers, instances)
    fig, ax = _new_figure()
    offsets, width = _offsets(len(solver_list))
    stats = data.groupby(["solver", "instance"])["cost"].agg(["mean", "min", "max"])
    for offset, solver in zip(offsets, solver_list):
        for x, instance in enumerate(instance_list):
            if (solver, instance) not in stats.index:
                continue
            row = stats.loc[(solver, instance)]
            ax.bar(x + offset, row["mean"], width, color=colors[solver], edgecolor=SURFACE, linewidth=1)
            if row["max"] > row["min"]:
                ax.vlines(x + offset, row["min"], row["max"], color=INK, linewidth=1)
    extra = []
    if show_bks and "bks" in data:
        bks = data.groupby("instance")["bks"].first()
        for x, instance in enumerate(instance_list):
            if pd.notna(bks.get(instance)):
                ax.hlines(bks[instance], x - 0.42, x + 0.42, color=INK, linewidth=1.6)
        extra.append((Line2D([], [], color=INK, linewidth=1.6), "best known (BKS)"))
    _instance_axis(ax, instance_list)
    ax.set_ylabel("Total distance")
    ax.set_title(title or "Total cost per instance (mean over seeds; whiskers: best–worst seed)")
    _headroom(ax)
    _legend(ax, solver_list, colors, extra)
    return fig


def plot_gap_to_bks(runs: pd.DataFrame, *, solvers: Sequence[str] | None = None,
                    instances: Sequence[str] | None = None, show_cfrs: bool = True,
                    statistic: str = "mean", title: str | None = None) -> plt.Figure:
    """Gap to the best-known solution (%) per instance and solver, plus the average.

    Args:
        statistic: ``"mean"`` (mean gap over seeds) or ``"best"`` (best seed).
        show_cfrs: mark the gap of the paper's CFRS heuristic (a published greedy baseline).
    """
    data, solver_list, instance_list, colors = _select(feasible(runs), solvers, instances)
    data = data.dropna(subset=["gap_bks_pct"])
    instance_list = [name for name in instance_list if name in set(data["instance"])]
    aggregate = "mean" if statistic == "mean" else "min"
    gaps = data.groupby(["solver", "instance"])["gap_bks_pct"].agg(aggregate)
    fig, ax = _new_figure()
    offsets, width = _offsets(len(solver_list))
    average_x = len(instance_list) + 0.4
    for offset, solver in zip(offsets, solver_list):
        values = [gaps.get((solver, instance), np.nan) for instance in instance_list]
        ax.bar(np.arange(len(instance_list)) + offset, values, width, color=colors[solver],
               edgecolor=SURFACE, linewidth=1)
        if np.isfinite(np.nanmean(values)):
            mean = np.nanmean(values)
            ax.bar(average_x + offset, mean, width, color=colors[solver], edgecolor=SURFACE, linewidth=1)
            # Vertical labels: several small averages side by side would otherwise overlap.
            ax.annotate(f"{mean:.1f}%" if mean >= 1 else f"{mean:.2f}%", (average_x + offset, mean),
                        xytext=(0, 3), textcoords="offset points", ha="center", va="bottom",
                        rotation=90 if len(solver_list) > 3 else 0, fontsize=7, color=INK_SECONDARY,
                        zorder=6, bbox={"boxstyle": "square,pad=0.1", "facecolor": SURFACE,
                                        "edgecolor": "none"})
    extra = []
    if show_cfrs and data["cfrs"].notna().any():
        reference = data.groupby("instance")[["cfrs", "bks"]].first()
        cfrs_gap = 100 * (reference["cfrs"] / reference["bks"] - 1)
        xs = [x for x, name in enumerate(instance_list) if pd.notna(cfrs_gap.get(name))]
        ax.scatter(xs, [cfrs_gap[instance_list[x]] for x in xs], marker="D", s=22, facecolor=SURFACE,
                   edgecolor=INK, linewidth=1.2, zorder=4)
        ax.scatter([average_x], [cfrs_gap[instance_list].mean()], marker="D", s=22, facecolor=SURFACE,
                   edgecolor=INK, linewidth=1.2, zorder=4)
        extra.append((Line2D([], [], marker="D", markerfacecolor=SURFACE, markeredgecolor=INK,
                             linestyle="none"), "paper CFRS (greedy)"))
    ax.axvline(len(instance_list) - 0.3, color=GRID, linewidth=0.8)
    ticks = list(range(len(instance_list))) + [average_x]
    ax.set_xticks(ticks)
    ax.set_xticklabels([short_name(n) for n in instance_list] + ["average"], rotation=30, ha="right")
    ax.set_xlim(-0.6, average_x + 0.6)
    ax.set_xlabel("Instance (n-p-QV/1000-type)")
    ax.set_ylabel(f"Gap to BKS (%), {statistic} over seeds")
    ax.set_title(title or "Gap to the best-known solution (Villegas et al., 2010)")
    _headroom(ax)
    _legend(ax, solver_list, colors, extra)
    return fig


def plot_seed_dispersion(runs: pd.DataFrame, *, solvers: Sequence[str] | None = None,
                         instances: Sequence[str] | None = None, value: str = "gap_bks_pct",
                         title: str | None = None) -> plt.Figure:
    """One dot per seed and a bar for the mean, per instance and solver.

    Shows how much a result depends on the seed ("luck"). Gaps (%) are used by
    default so instances of different sizes share one scale; use
    ``value="cost"`` for raw distances.
    """
    data, solver_list, instance_list, colors = _select(feasible(runs), solvers, instances)
    data = data.dropna(subset=[value])
    fig, ax = _new_figure()
    offsets, width = _offsets(len(solver_list))
    seeds = sorted(int(seed) for seed in data["seed"].unique())
    seed_shift = {seed: (i - (len(seeds) - 1) / 2) * width * 0.25 for i, seed in enumerate(seeds)}
    for offset, solver in zip(offsets, solver_list):
        subset = data[data["solver"] == solver]
        for x, instance in enumerate(instance_list):
            points = subset[subset["instance"] == instance]
            if points.empty:
                continue
            xs = [x + offset + seed_shift[s] for s in points["seed"]]
            ax.scatter(xs, points[value], s=24, color=colors[solver], edgecolor=SURFACE,
                       linewidth=0.8, zorder=3)
            ax.hlines(points[value].mean(), x + offset - width * 0.45, x + offset + width * 0.45,
                      color=INK, linewidth=1.4, zorder=4)
    ax.grid(axis="x", visible=False)
    _instance_axis(ax, instance_list)
    ax.set_ylabel("Gap to BKS (%)" if value == "gap_bks_pct" else value.replace("_", " "))
    ax.set_title(title or f"Variation across seeds {seeds} (dots: seeds, black tick: mean)")
    _headroom(ax)
    _legend(ax, solver_list, colors, [(Line2D([], [], color=INK, linewidth=1.4), "mean")], marker="o")
    return fig


def plot_runtime(runs: pd.DataFrame, *, solvers: Sequence[str] | None = None,
                 instances: Sequence[str] | None = None, time_limit: float | None = 30.0,
                 title: str | None = None) -> plt.Figure:
    """Wall-clock time per run (log scale): mean dot with min–max range, time limit line."""
    data, solver_list, instance_list, colors = _select(runs.dropna(subset=["seconds"]), solvers, instances)
    fig, ax = _new_figure()
    offsets, _ = _offsets(len(solver_list))
    stats = data.groupby(["solver", "instance"])["seconds"].agg(["mean", "min", "max"])
    for offset, solver in zip(offsets, solver_list):
        for x, instance in enumerate(instance_list):
            if (solver, instance) not in stats.index:
                continue
            row = stats.loc[(solver, instance)]
            ax.vlines(x + offset, row["min"], row["max"], color=colors[solver], linewidth=2, alpha=0.6)
            ax.scatter(x + offset, row["mean"], s=30, color=colors[solver], edgecolor=SURFACE,
                       linewidth=0.8, zorder=3)
    extra = []
    ax.set_yscale("log")
    if time_limit:
        ax.axhline(time_limit, color=INK_SECONDARY, linewidth=1.2)
        ax.annotate(f"time limit {time_limit:g} s", (len(instance_list) - 0.5, time_limit),
                    xytext=(0, 4), textcoords="offset points", ha="right", fontsize=8,
                    color=INK_SECONDARY)
    low = data["seconds"].min()
    ax.set_ylim(low / 3, (time_limit or data["seconds"].max()) * 4)
    _instance_axis(ax, instance_list)
    ax.set_ylabel("Wall-clock time per run (s, log scale)")
    ax.set_title(title or "Running time (harness measurement, process start-up included)")
    _legend(ax, solver_list, colors, extra, marker="o")
    return fig


def plot_cost_decomposition(runs: pd.DataFrame, *, solvers: Sequence[str] | None = None,
                            instances: Sequence[str] | None = None, share: bool = False,
                            title: str | None = None) -> plt.Figure:
    """Stacked bars: main tour (hatched) + truck trips (solid), mean over seeds.

    Args:
        share: plot the main-tour share of the total (%) instead of distances.
    """
    data, solver_list, instance_list, colors = _select(feasible(runs), solvers, instances)
    means = data.groupby(["solver", "instance"])[["main_cost", "subroute_cost"]].mean()
    fig, ax = _new_figure()
    offsets, width = _offsets(len(solver_list))
    for offset, solver in zip(offsets, solver_list):
        for x, instance in enumerate(instance_list):
            if (solver, instance) not in means.index:
                continue
            main, trips = means.loc[(solver, instance)]
            if share:
                main, trips = 100 * main / (main + trips), 100 * trips / (main + trips)
            ax.bar(x + offset, trips, width, color=colors[solver], edgecolor=SURFACE, linewidth=1)
            ax.bar(x + offset, main, width, bottom=trips, color=SURFACE, edgecolor=colors[solver],
                   hatch="////", linewidth=1)
    extra = [(Patch(facecolor=INK, edgecolor=INK), "truck trips (solid part)"),
             (Patch(facecolor=SURFACE, edgecolor=INK, hatch="////"), "main tour (hatched part)")]
    _instance_axis(ax, instance_list)
    ax.set_ylabel("Share of total cost (%)" if share else "Distance (mean over seeds)")
    ax.set_title(title or "Cost decomposition: main tour vs truck trips")
    _headroom(ax)
    _legend(ax, solver_list, colors, extra)
    return fig


def plot_satellites_opened(runs: pd.DataFrame, *, solvers: Sequence[str] | None = None,
                           instances: Sequence[str] | None = None,
                           title: str | None = None) -> plt.Figure:
    """Two panels sharing the x axis: satellites opened (with p available) and number of trips."""
    data, solver_list, instance_list, colors = _select(feasible(runs), solvers, instances)
    means = data.groupby(["solver", "instance"])[["n_satellites_used", "n_subroutes"]].mean()
    available = data.groupby("instance")["p"].first() if "p" in data else pd.Series(dtype=float)
    fig, (top, bottom) = plt.subplots(2, 1, figsize=(8, 5), sharex=True, layout="constrained")
    offsets, width = _offsets(len(solver_list))
    for offset, solver in zip(offsets, solver_list):
        for x, instance in enumerate(instance_list):
            if (solver, instance) not in means.index:
                continue
            sats, trips = means.loc[(solver, instance)]
            top.bar(x + offset, sats, width, color=colors[solver], edgecolor=SURFACE, linewidth=1)
            bottom.bar(x + offset, trips, width, color=colors[solver], edgecolor=SURFACE, linewidth=1)
    extra = []
    if not available.empty:
        for x, instance in enumerate(instance_list):
            if pd.notna(available.get(instance)):
                top.hlines(available[instance], x - 0.42, x + 0.42, color=INK, linewidth=1.6)
        extra.append((Line2D([], [], color=INK, linewidth=1.6), "satellites available (p)"))
    top.set_ylabel("Satellites opened")
    bottom.set_ylabel("Truck trips")
    top.set_title(title or "Route structure: satellites opened and number of truck trips")
    _instance_axis(bottom, instance_list)
    _headroom(top)
    _legend(top, solver_list, colors, extra)
    return fig


def plot_convergence(traces: pd.DataFrame, instance: str, *, solvers: Sequence[str] | None = None,
                     seeds: Sequence[int] | None = None, bks: float | None = None,
                     time_limit: float | None = 30.0, title: str | None = None) -> plt.Figure:
    """Best cost found over time on one instance (one step line per solver and seed).

    Uses ``traces.csv`` (lines ``trace t=… cost=…`` printed by the solver plus the
    final summary line). A method without intermediate points (the greedy) is a
    single dot at its finishing time.
    """
    data = traces[traces["instance"] == instance]
    if solvers is not None:
        data = data[data["solver"].isin(solvers)]
    if seeds is not None:
        data = data[data["seed"].isin(seeds)]
    solver_list = list(solvers) if solvers is not None else order_solvers(data["solver"].unique())
    colors = solver_colors(solver_list)
    fig, ax = _new_figure(7.0, 3.6)
    for solver in solver_list:
        for _, run in data[data["solver"] == solver].groupby("seed"):
            run = run.sort_values("time_s")
            times = np.maximum(run["time_s"].to_numpy(), 1e-4)
            costs = np.minimum.accumulate(run["cost"].to_numpy())
            if len(times) == 1:
                ax.scatter(times, costs, s=30, color=colors[solver], edgecolor=SURFACE, zorder=3)
            else:
                ax.step(times, costs, where="post", color=colors[solver], linewidth=1.6, alpha=0.85)
    extra = []
    if bks:
        ax.axhline(bks, color=INK, linewidth=1.2)
        extra.append((Line2D([], [], color=INK, linewidth=1.2), "best known (BKS)"))
    if time_limit:
        ax.axvline(time_limit, color=INK_SECONDARY, linewidth=1)
        ax.annotate(f"time limit {time_limit:g} s", (time_limit, 1), xycoords=("data", "axes fraction"),
                    xytext=(-4, -12), textcoords="offset points", ha="right", fontsize=8,
                    color=INK_SECONDARY)
    ax.set_xscale("log")
    if not data.empty:
        low, high = data["cost"].min(), data["cost"].max()
        if bks:
            low = min(low, bks)
        pad = max((high - low) * 0.08, high * 0.01)
        ax.set_ylim(low - pad, high + pad)
        ax.set_xlim(max(data["time_s"].min(), 1e-4) / 3, (time_limit or data["time_s"].max()) * 2)
    ax.grid(axis="x", visible=True)
    ax.set_xlabel("Time since start (s, log scale)")
    ax.set_ylabel("Best total distance so far")
    ax.set_title(title or f"Convergence on {instance} (one line per seed)")
    _legend(ax, solver_list, colors, extra, marker="o")
    return fig


def plot_ablation(runs: pd.DataFrame, configurations: Sequence[str], *,
                  labels: Sequence[str] | None = None, show_cfrs: bool = True,
                  title: str | None = None) -> plt.Figure:
    """Ablation study: mean gap to the BKS for cumulative configurations.

    Each configuration adds one component to the previous one (e.g. greedy,
    + main tour, + 2-opt, + relocate, + satellite change). Bars give the mean
    gap over instances (each instance: mean over seeds); thin grey lines follow
    every instance across the configurations. Colour follows the method: the
    greedy keeps the greedy colour and every local search variant the local
    search colour; the configurations are told apart by their axis labels.

    Args:
        runs: Tidy run table (one experiment containing the configurations).
        configurations: Solver names, in the cumulative order to draw.
        labels: Axis labels (default: the solver names).
        show_cfrs: dashed line at the mean gap of the paper's CFRS heuristic.
        title: Figure title.
    """
    data = feasible(runs).dropna(subset=["gap_bks_pct"])
    data = data[data["solver"].isin(configurations)]
    gaps = data.groupby(["solver", "instance"])["gap_bks_pct"].mean().unstack("instance")
    gaps = gaps.reindex(list(configurations))
    instance_list = ordered_instances(gaps.columns)
    means = gaps[instance_list].mean(axis=1)
    x = np.arange(len(configurations))
    colors = [CATEGORICAL[0] if "greedy" in name.lower() else CATEGORICAL[1] for name in configurations]
    fig, ax = _new_figure(7.0, 3.8)
    ax.bar(x, means.to_numpy(), 0.55, color=colors, edgecolor=SURFACE, linewidth=1, zorder=2)
    for instance in instance_list:
        ax.plot(x, gaps[instance].to_numpy(), color=INK_MUTED, linewidth=0.8, alpha=0.6,
                marker="o", markersize=2.5, zorder=3)
    extra = [(Patch(facecolor=CATEGORICAL[0], edgecolor=SURFACE), "greedy (mean over instances)"),
             (Patch(facecolor=CATEGORICAL[1], edgecolor=SURFACE), "local search (mean over instances)"),
             (Line2D([], [], color=INK_MUTED, linewidth=0.8, marker="o", markersize=2.5), "one instance")]
    if show_cfrs and data["cfrs"].notna().any():
        reference = data.groupby("instance")[["cfrs", "bks"]].first().loc[instance_list]
        cfrs_mean = float((100 * (reference["cfrs"] / reference["bks"] - 1)).mean())
        ax.axhline(cfrs_mean, color=INK, linewidth=1.1, linestyle="--", zorder=1)
        extra.append((Line2D([], [], color=INK, linewidth=1.1, linestyle="--"),
                      f"paper CFRS, mean {cfrs_mean:.1f}%"))
    # The mean value goes in the axis label, where no instance line can cross it.
    names = list(labels) if labels is not None else list(configurations)
    ax.set_xticks(x)
    ax.set_xticklabels([f"{name}\nmean {mean:.1f}%" for name, mean in zip(names, means.to_numpy())])
    ax.set_xlim(-0.6, len(configurations) - 0.4)
    ax.set_ylim(bottom=0)
    ax.set_xlabel("Configuration (each adds one component to the previous one)")
    ax.set_ylabel("Gap to BKS (%)")
    ax.set_title(title or "Ablation: contribution of each local search component")
    _headroom(ax, 1.08)
    handles, names = zip(*extra)
    fig.legend(handles, names, loc="outside lower center", ncols=2)
    return fig


def plot_gap_over_time(runs: pd.DataFrame, traces: pd.DataFrame, solvers: Sequence[str], *,
                       times: Sequence[float] | None = None, time_limit: float | None = 30.0,
                       title: str | None = None) -> plt.Figure:
    """Mean gap (%) of the best solution found so far, as a function of time.

    For each run, the best-so-far cost at time t is the best trace point at or
    before t (``traces.csv``: one point per improvement, plus the final line).
    The curve is the mean over instances and seeds of the gap to the BKS. A run
    with no point yet at time t is left out at that time.

    Args:
        runs: Tidy run table (for the BKS of each instance).
        traces: Trace table of the same experiment.
        solvers: Solvers to draw, in legend order.
        times: Evaluation times in seconds (default: 40 log-spaced values, 0.01–28.5 s).
        time_limit: Draw the time limit as a vertical line (None to skip).
        title: Figure title.
    """
    grid = np.array(times) if times is not None else np.logspace(-2, np.log10(28.5), 40)
    bks = runs.groupby("instance")["bks"].first().astype(float)
    colors = solver_colors(list(solvers))
    fig, ax = _new_figure(7.0, 3.6)
    for solver in solvers:
        data = traces[traces["solver"] == solver]
        curves = []
        for (instance, _seed), run in data.groupby(["instance", "seed"]):
            run = run.sort_values("time_s")
            best = np.minimum.accumulate(run["cost"].to_numpy())
            index = np.searchsorted(run["time_s"].to_numpy(), grid, side="right") - 1
            gap = np.where(index >= 0, 100 * (best[np.clip(index, 0, None)] / bks[instance] - 1), np.nan)
            curves.append(gap)
        mean = np.nanmean(np.vstack(curves), axis=0)
        ax.plot(grid, mean, color=colors[solver], linewidth=1.8, marker="o", markersize=3)
    if time_limit:
        ax.axvline(time_limit, color=INK_SECONDARY, linewidth=1)
    ax.set_xscale("log")
    ax.set_yscale("log")
    ticks = [t for t in (0.1, 0.2, 0.5, 1, 2, 5, 10, 20, 50) if t <= ax.get_ylim()[1] * 1.5]
    ax.set_yticks(ticks)
    ax.set_yticklabels([f"{t:g}" for t in ticks])
    ax.yaxis.set_minor_formatter(matplotlib.ticker.NullFormatter())
    ax.grid(axis="x", visible=True)
    ax.set_xlabel("Time since start (s, log scale)")
    ax.set_ylabel("Mean gap to BKS (%, log scale)")
    ax.set_title(title or "Gap of the best solution found so far")
    _legend(ax, list(solvers), colors, marker="o")
    return fig


# ----------------------------------------------------------------------------- route maps

def _draw_solution(ax: plt.Axes, instance: dict, solution: dict, title: str,
                   trip_color: str = CATEGORICAL[0]) -> None:
    """Draw one solution on ``ax``: trips (thin, coloured), main tour (thick, ink)."""
    coordinates = {instance["depot"]["id"]: (instance["depot"]["x"], instance["depot"]["y"])}
    for node in instance["satellites"] + instance["customers"]:
        coordinates[node["id"]] = (node["x"], node["y"])
    for trip in solution["truck_routes"]:
        path = [trip["satellite"], *trip["customers"], trip["satellite"]]
        ax.plot(*zip(*(coordinates[n] for n in path)), color=trip_color, linewidth=1.0, alpha=0.9, zorder=2)
    main = solution["main_route"]
    ax.plot(*zip(*(coordinates[n] for n in main)), color=INK, linewidth=2.2, zorder=3)
    customers = np.array([(c["x"], c["y"]) for c in instance["customers"]])
    ax.scatter(customers[:, 0], customers[:, 1], s=10, color=INK_SECONDARY, zorder=4, linewidth=0)
    opened = set(main[1:-1])
    for node in instance["satellites"]:
        is_open = node["id"] in opened
        ax.scatter(node["x"], node["y"], marker="s", s=46, zorder=5, linewidth=1.3,
                   facecolor=INK if is_open else SURFACE, edgecolor=INK if is_open else INK_MUTED)
    depot = instance["depot"]
    ax.scatter(depot["x"], depot["y"], marker="*", s=220, color=INK, edgecolor=SURFACE, zorder=6)
    ax.set_title(title, fontsize=9.5)
    ax.set_aspect("equal", adjustable="datalim")
    ax.grid(False)
    ax.set_xticks([])
    ax.set_yticks([])
    for spine in ax.spines.values():
        spine.set_visible(False)


def plot_routes(instance: dict, solutions: Sequence[tuple[str, dict]], *,
                costs: Sequence[float | None] | None = None, title: str | None = None,
                label_nodes: bool = False) -> plt.Figure:
    """Route maps of one or several solutions of the same instance, side by side.

    Args:
        instance: Instance JSON (course format).
        solutions: ``[(label, solution JSON), …]`` – e.g. greedy vs. final method.
        costs: Optional total cost per solution, shown in the panel titles.
        label_nodes: Write node ids next to the nodes (for small instances).
    """
    count = len(solutions)
    fig, axes = plt.subplots(1, count, figsize=(4.2 * count, 4.4), layout="constrained", squeeze=False)
    for index, (label, solution) in enumerate(solutions):
        ax = axes[0][index]
        cost = costs[index] if costs else None
        panel_title = label if cost is None else f"{label} — cost {cost:.2f}"
        _draw_solution(ax, instance, solution, panel_title)
        if label_nodes:
            for node in [instance["depot"], *instance["satellites"], *instance["customers"]]:
                ax.annotate(str(node["id"]), (node["x"], node["y"]), xytext=(5, 5),
                            textcoords="offset points", fontsize=8, color=INK_SECONDARY)
    handles = [Line2D([], [], color=INK, linewidth=2.2, label="main tour (truck + trailer)"),
               Line2D([], [], color=CATEGORICAL[0], linewidth=1.0, label="truck-only trips"),
               Line2D([], [], marker="*", color=INK, linestyle="none", markersize=11, label="depot"),
               Line2D([], [], marker="s", color=INK, linestyle="none", markersize=6, label="satellite (used)"),
               Line2D([], [], marker="s", markerfacecolor=SURFACE, markeredgecolor=INK_MUTED,
                      linestyle="none", markersize=6, label="satellite (unused)"),
               Line2D([], [], marker="o", color=INK_SECONDARY, linestyle="none", markersize=4,
                      label="customer")]
    fig.legend(handles=handles, loc="outside lower center", ncols=3, frameon=False, fontsize=8)
    fig.suptitle(title or instance.get("name", ""), x=0.02, ha="left", fontweight="bold", fontsize=10.5)
    return fig
