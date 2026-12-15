# Makefile — STTRPSD solver, Group 1 (IMT Mines Alès).
#
# Usage (from the repository root):
#   make              build the solver: bin/sttrpsd_solver (bin/sttrpsd_solver.exe on Windows)
#   make test         C++ unit tests + integration checks against the official scorer
#   make sanitize     same tests with AddressSanitizer + UBSan (macOS/Linux only)
#   make bench        benchmark EXPERIMENT (default session3_meta, ~46 min; also session3_budget,
#                     session1_greedy, session2_ls, session2_ls_ablation) with the official
#                     harness, in series, in a fresh output/ directory; add RECORD=1 to store
#                     it in results/EXPERIMENT/
#   make record       store an existing run:  make record EXPERIMENT=session3_meta RUN=output/<run>
#   make figures      figures of results/EXPERIMENT/ (needs the analysis venv: `uv sync`);
#                     an EXPERIMENT whose name contains "ablation" also gets the ablation figure
#   make report-assets  regenerate report/figures/*.pdf and report/tables/*.tex from results/
#                     (needs the analysis venv: `uv sync`)
#   make clean        remove bin/ and build/
#
# Requirements: a C++17 compiler (g++ >= 7 or clang >= 5) and GNU make.
# The test/bench/record targets also need Python >= 3.10 (override with PYTHON=...),
# standard library only. Only `make figures` needs third-party packages (uv / requirements.txt).
# On Windows use MSYS2/MinGW-w64 and run `mingw32-make` (or `make`) from the MSYS2 shell.
# Every source file is compiled in one command per binary: the project is
# small, so there is no object-file bookkeeping to go wrong.

CXX      ?= g++
CXXFLAGS ?= -std=c++17 -O2 -Wall -Wextra -pedantic
SANFLAGS := -std=c++17 -O1 -g -Wall -Wextra -pedantic \
            -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer

ifeq ($(OS),Windows_NT)
  EXE            := .exe
  PYTHON         ?= python
  # Static runtime: the .exe runs without MinGW DLLs on PATH.
  # -municode selects wmain (UTF-16 arguments, so non-ASCII paths work).
  SOLVER_LDFLAGS := -static -municode
  TEST_LDFLAGS   := -static
else
  EXE            :=
  PYTHON         ?= python3
  SOLVER_LDFLAGS :=
  TEST_LDFLAGS   :=
endif

SRC_DIR     := solver/src
TEST_DIR    := solver/tests
LIB_SOURCES := $(filter-out $(SRC_DIR)/main.cpp,$(wildcard $(SRC_DIR)/*.cpp))
HEADERS     := $(wildcard $(SRC_DIR)/*.hpp)
TEST_FILES  := $(wildcard $(TEST_DIR)/*.cpp) $(wildcard $(TEST_DIR)/*.hpp)
TEST_SOURCES := $(wildcard $(TEST_DIR)/*.cpp)

SOLVER      := bin/sttrpsd_solver$(EXE)
UNIT_TESTS  := build/unit_tests$(EXE)
ASAN_SOLVER := build/asan/sttrpsd_solver
ASAN_TESTS  := build/asan/unit_tests

EXPERIMENT  ?= session3_meta
RUN         ?=
UV          ?= uv

.PHONY: all test sanitize bench record figures report-assets clean

all: $(SOLVER)

$(SOLVER): $(LIB_SOURCES) $(SRC_DIR)/main.cpp $(HEADERS)
	@mkdir -p bin
	$(CXX) $(CXXFLAGS) -o $@ $(LIB_SOURCES) $(SRC_DIR)/main.cpp $(SOLVER_LDFLAGS)

$(UNIT_TESTS): $(LIB_SOURCES) $(HEADERS) $(TEST_FILES)
	@mkdir -p build
	$(CXX) $(CXXFLAGS) -I$(SRC_DIR) -o $@ $(LIB_SOURCES) $(TEST_SOURCES) $(TEST_LDFLAGS)

test: $(SOLVER) $(UNIT_TESTS)
	./$(UNIT_TESTS)
	$(PYTHON) scripts/check_all.py --solver $(SOLVER)

$(ASAN_SOLVER): $(LIB_SOURCES) $(SRC_DIR)/main.cpp $(HEADERS)
	@mkdir -p build/asan
	$(CXX) $(SANFLAGS) -o $@ $(LIB_SOURCES) $(SRC_DIR)/main.cpp

$(ASAN_TESTS): $(LIB_SOURCES) $(HEADERS) $(TEST_FILES)
	@mkdir -p build/asan
	$(CXX) $(SANFLAGS) -I$(SRC_DIR) -o $@ $(LIB_SOURCES) $(TEST_SOURCES)

sanitize: $(ASAN_SOLVER) $(ASAN_TESTS)
	./$(ASAN_TESTS)
	$(PYTHON) scripts/check_all.py --solver $(ASAN_SOLVER)

bench: $(SOLVER)
	$(PYTHON) scripts/bench.py --experiment $(EXPERIMENT) $(if $(RECORD),--record,) $(if $(FORCE),--force,)

record:
	$(PYTHON) scripts/record.py --run "$(RUN)" --experiment $(EXPERIMENT) $(if $(FORCE),--force,)

figures:
	$(UV) run python -m analysis.make_figures --experiment results/$(EXPERIMENT) $(if $(findstring ablation,$(EXPERIMENT)),--ablation,)

report-assets:
	$(UV) run python -m analysis.report_assets

clean:
	rm -rf bin build
