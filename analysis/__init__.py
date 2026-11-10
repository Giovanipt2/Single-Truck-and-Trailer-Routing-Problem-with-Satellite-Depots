"""Figures and statistics for the STTRPSD project report (Group 1, IMT Mines Alès).

This package is used only to analyse recorded experiments (``results/<experiment>/``)
and needs the third-party packages listed in ``pyproject.toml`` / ``requirements.txt``.
The solver, the tests and the benchmark pipeline do not depend on it.

Modules:
    data          loading of recorded experiments, instances and solutions
    style         shared visual style, colour assignment and figure saving
    plots         plotting functions (one figure each)
    make_figures  command-line entry point that produces every figure
"""
