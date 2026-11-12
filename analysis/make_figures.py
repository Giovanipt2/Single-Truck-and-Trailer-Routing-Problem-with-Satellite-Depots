"""Generate every report figure for one or several recorded experiments.

Examples (from the repository root, inside the analysis environment)::

    uv run python -m analysis.make_figures --experiment results/session1_greedy
    uv run python -m analysis.make_figures --experiment results/session2_ls
    uv run python -m analysis.make_figures --experiment results/session2_ls_ablation --ablation
    uv run python -m analysis.make_figures --experiment results/session1_greedy \\
        --experiment results/session2_ls --out results/final_comparison/figures
    uv run python -m analysis.make_figures --toy docs/figures/toy_solution

Figures (PDF for LaTeX + PNG for Markdown) written to ``--out``
(default: ``<first experiment>/figures``):

======================  ======================================================
cost_by_instance        mean cost per instance and solver, best–worst seed, BKS
gap_to_bks              gap to the best-known solution (%) + average, paper CFRS
seed_dispersion         one dot per seed + mean (gap %), "luck" across seeds
runtime                 wall-clock time per run (log scale) vs the time limit
cost_decomposition      main tour vs truck trips (stacked)
satellites_opened       satellites opened (vs p) and number of trips
convergence_<inst>      best cost over time on selected instances
routes_<inst>           route maps of every solver's seed-0 solution
ablation                (``--ablation`` only) mean gap per cumulative configuration,
                        in the solver order of the experiment's ``config.json``
======================  ======================================================

With ``--ablation`` the per-instance figures above are also drawn, with the
solvers in configuration order.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from . import plots
from .data import (COURSE_TOOLS, feasible, find_instance_file, load_json, load_runs, load_traces,
                   ordered_instances, solution_path)
from .style import order_solvers, save, short_solver

DEFAULT_ROUTE_INSTANCES = ("STTRP-50-10-1-c", "STTRP-100-20-1-rd")


def route_figures(experiments: list[Path], runs, instances: list[str], seed: int, out: Path,
                  formats: list[str]) -> list[Path]:
    """Route maps of every solver (given seed) for each requested instance."""
    written = []
    solvers = order_solvers(runs["solver"].unique())
    for instance in instances:
        panels, costs = [], []
        for solver in solvers:
            row = runs[(runs["solver"] == solver) & (runs["instance"] == instance) & (runs["seed"] == seed)]
            if row.empty or row.iloc[0]["status"] != "feasible":
                continue
            row = row.iloc[0]
            path = solution_path(Path(next(e for e in experiments if e.name == row["experiment"])),
                                 row["solver_slug"], instance, seed)
            if path.is_file():
                panels.append((short_solver(solver), load_json(path)))
                costs.append(float(row["cost"]))
        if panels:
            fig = plots.plot_routes(load_json(find_instance_file(instance)), panels, costs=costs,
                                    title=f"{instance} — solutions for seed {seed}")
            written += save(fig, out, f"routes_{instance}", formats)
    return written


def ablation_labels(names: list[str]) -> list[str]:
    """Short axis labels: ``"A2 + 2opt"`` -> ``"A2\\n+ 2opt"``, parentheses dropped."""
    labels = []
    for name in names:
        head, _, tail = name.partition(" ")
        labels.append(f"{head}\n{tail.split(' (')[0]}" if tail else head)
    return labels


def toy_figure(output_stem: Path, formats: list[str]) -> list[Path]:
    """Worked example of the course (examples/toy.json + toy_solution.json)."""
    instance = load_json(COURSE_TOOLS / "examples" / "toy.json")
    solution = load_json(COURSE_TOOLS / "examples" / "toy_solution.json")
    fig = plots.plot_routes(instance, [("toy example", solution)], costs=[41.54982318546315],
                            title="Course toy instance: main tour 0-1-2-0, trips (1;3,4), (2;5), (2;6)",
                            label_nodes=True)
    return save(fig, output_stem.parent, output_stem.name, formats)


def main() -> int:
    """Command-line entry point."""
    parser = argparse.ArgumentParser(description="Generate report figures from recorded experiments.")
    parser.add_argument("--experiment", type=Path, action="append", default=[],
                        help="recorded experiment directory (repeat to compare experiments)")
    parser.add_argument("--out", type=Path, help="output directory (default: <first experiment>/figures)")
    parser.add_argument("--solvers", nargs="*", help="subset of solver names to plot")
    parser.add_argument("--routes", nargs="*", default=list(DEFAULT_ROUTE_INSTANCES),
                        help="instances for route maps and convergence plots")
    parser.add_argument("--seed", type=int, default=0, help="seed of the solutions drawn in route maps")
    parser.add_argument("--formats", nargs="+", default=["pdf", "png"])
    parser.add_argument("--toy", type=Path, help="also draw the course toy example to this path stem")
    parser.add_argument("--ablation", action="store_true",
                        help="ablation experiment: add the ablation figure (configurations in config order)")
    args = parser.parse_args()

    written: list[Path] = []
    if args.toy:
        written += toy_figure(args.toy, args.formats)
    if args.experiment:
        experiments = [path.resolve() for path in args.experiment]
        out = args.out or experiments[0] / "figures"
        runs = load_runs(experiments)
        traces = load_traces(experiments)
        solvers = args.solvers
        if args.ablation:
            config = json.loads((experiments[0] / "config.json").read_text(encoding="utf-8"))
            configurations = [solver["name"] for solver in config["solvers"]]
            solvers = solvers or configurations
            fig = plots.plot_ablation(runs, configurations, labels=ablation_labels(configurations))
            written += save(fig, out, "ablation", args.formats)
        written += save(plots.plot_cost_by_instance(runs, solvers=solvers), out, "cost_by_instance", args.formats)
        written += save(plots.plot_gap_to_bks(runs, solvers=solvers), out, "gap_to_bks", args.formats)
        written += save(plots.plot_seed_dispersion(runs, solvers=solvers), out, "seed_dispersion", args.formats)
        written += save(plots.plot_runtime(runs, solvers=solvers), out, "runtime", args.formats)
        written += save(plots.plot_cost_decomposition(runs, solvers=solvers), out, "cost_decomposition",
                        args.formats)
        written += save(plots.plot_satellites_opened(runs, solvers=solvers), out, "satellites_opened",
                        args.formats)
        available = set(ordered_instances(feasible(runs)["instance"]))
        chosen = [name for name in args.routes if name in available]
        for instance in chosen:
            bks = runs.loc[runs["instance"] == instance, "bks"].dropna()
            fig = plots.plot_convergence(traces, instance, solvers=solvers,
                                         bks=float(bks.iloc[0]) if not bks.empty else None)
            written += save(fig, out, f"convergence_{instance}", args.formats)
        selected = runs if not solvers else runs[runs["solver"].isin(solvers)]
        written += route_figures(experiments, selected, chosen, args.seed, out, args.formats)
    if not written:
        parser.error("nothing to do: give --experiment and/or --toy")
    for path in written:
        print(path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
