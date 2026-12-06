# Flint v2

Flint v2 is a conflict-driven clause-learning (CDCL) SAT solver written from
scratch in C++20. It has no dependencies beyond the C++ standard library and
ships with its own DIMACS parser, deterministic instance generators, an
independent RUP proof checker, and a small command-line interface.

The solver is intentionally compact and readable. Every component lives in a
single `src/` directory and the public headers are plain C++, so the project can
be embedded in another program or used on its own from the terminal.

## Features

- Two-watched-literal unit propagation.
- First-UIP conflict analysis with recursive clause minimization.
- VSIDS branching, phase saving, geometric and Luby restarts.
- Learned-clause reduction with activity and LBD heuristics.
- Arena-based clause storage with garbage collection.
- Incremental solving under assumptions and unsat-core extraction.
- RUP proof logging and an independent RUP checker.
- Portfolio mode: independent workers with diversified configurations, and the
  first definitive result wins. A deterministic option forces a single worker.
- Deterministic generators for random 3-SAT, the pigeonhole principle, and
  graph colouring.
- DIMACS reader/writer and standalone model verification.
- Unit tests integrated with CTest.

## Requirements

- A C++20 compiler (GCC 11+, Clang 14+, or MSVC 19.3+).
- CMake 3.20 or newer.
- A build tool such as Ninja or Make.

No external libraries, package managers, network access, or special hardware
are required.

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

Run the tests:

```sh
ctest --test-dir build --output-on-failure
```

The build produces two executables:

- `build/flint`: the command-line solver.
- `build/flint_tests`: the unit-test binary.

## Command-line interface

```
flint solve <file.cnf> [--proof FILE] [--check] [--threads N]
                       [--seed N] [--timeout SEC]
                       [--assume "1 -3 ..."] [--core]
flint check <file.cnf> <proof.drat>
flint stats <file.cnf>
flint gen 3sat  --out FILE --vars N --clauses M [--seed N]
flint gen php   --out FILE --holes N [--seed N]
flint gen color --out FILE --nodes N --colors K --edges M [--seed N]
flint bench [--threads N] [--seed N]
```

### Solving

```sh
flint solve instance.cnf
```

The output follows the DIMACS/competition convention:

```
s SATISFIABLE
v 1 -2 3 ...
c time 0.031s
c decisions 1234 conflicts 567 propagations 89012
```

Exit codes are `10` for satisfiable, `20` for unsatisfiable, `0` for unknown
(for example after a timeout), and `2` for a usage or input error.

`--check` verifies a returned model and reports the result. `--timeout` gives a
soft wall-clock limit in seconds. `--threads N` enables the portfolio solver.

### Assumptions and cores

```sh
flint solve instance.cnf --assume "1 -3 5" --core
```

When the assumptions are unsatisfiable, `--core` prints a subset of them that is
already contradictory:

```
s UNSATISFIABLE
c core 3 1 -5
```

Assumptions require a single worker; the current portfolio does not propagate
assumptions.

### Proofs

```sh
flint solve instance.cnf --proof instance.drat --check
flint check instance.cnf instance.drat
```

The proof is written in the DRAT line format: one clause per line, terminated by
`0`, with `d` marking a deletion. Flint only emits additions that are checkable
by reverse unit propagation (RUP), so the checker does not implement the RAT
rule. `check` prints `s PROOF VALID` or `s PROOF INVALID`, and exits with `0`
or `1` respectively.

Proof logging is available only without assumptions and with `--threads 1`,
because the portfolio does not currently produce a single shared proof.

### Generators

```sh
flint gen 3sat  --out random.cnf --vars 200 --clauses 852 --seed 1
flint gen php   --out php.cnf    --holes 7 --seed 1
flint gen color --out color.cnf  --nodes 40 --colors 4 --edges 200 --seed 1
```

All generators are deterministic for a given seed and write standard DIMACS to
the requested path. No generated instances are stored in the repository, so the
project stays small and every benchmark is reproducible from its seed.

The graph-colouring generator does not guarantee satisfiability; whether a
particular graph is `k`-colourable depends on the seed and the edge count.

### Statistics

```sh
flint stats instance.cnf
```

Prints the variable count, clause count, literal count, and the number of unit,
binary, empty, and longest clauses.

## Benchmarks

`flint bench` runs three deterministic instances at one and four workers:

```sh
flint bench --threads 4 --seed 1
```

Reference run (Release build; wall-clock timings vary by machine):

```
threads 4 seed 1

case        mode  result  time    conflicts  propagations
3sat-200   1    SATISFIABLE  0.103  7114  262527
3sat-200   N    SATISFIABLE  0.074  5019  191619
php-7      1    UNSATISFIABLE  0.056  4615  62741
php-7      N    UNSATISFIABLE  0.030  2503  31201
color-30   1    UNSATISFIABLE  0.001  96  3663
color-30   N    UNSATISFIABLE  0.002  96  3663
```

The instances are a random 3-SAT formula (200 variables, 852 clauses), the
pigeonhole principle with seven holes, and a random 30-vertex graph with four
colours and 120 edges. The concluding model of every satisfiable run is verified
before the command reports success.

The CMake project is portable and links `Threads::Threads`. A Linux run has not
been recorded yet; treat the timings above as a reference point rather than a
guarantee.

## Proof format

The proof format and checker are described in
[docs/proof-format.md](docs/proof-format.md). The short version:

- Each line is a clause terminated by `0`.
- A leading `d` marks a deletion.
- Every added clause must be derivable by reverse unit propagation from the
  formula and the clauses added before it.
- The proof must contain the empty clause.

## Design

The main pieces are:

| File | Responsibility |
| --- | --- |
| `src/lit.hpp` | Literal encoding helpers. |
| `src/formula.hpp/.cpp` | CNF representation, canonicalization, model checking. |
| `src/dimacs.hpp/.cpp` | DIMACS parsing and writing. |
| `src/solver.hpp/.cpp` | CDCL core, reduction, GC, assumptions, portfolio. |
| `src/drat.hpp/.cpp` | Proof writer and independent RUP checker. |
| `src/generator.hpp/.cpp` | Deterministic instance generators. |
| `src/main.cpp` | Command-line interface. |
| `tests/test_main.cpp` | Unit and integration tests. |

See [docs/design.md](docs/design.md) for the solver invariants and the main data
structures.

## Limitations and roadmap

- The portfolio runs independent workers and returns the first result. It does
  not share clauses, proofs, or learnt information between workers yet.
- Proof checking is RUP-only. RAT steps are rejected.
- There is no preprocessing, inprocessing, or clause vivification.
- The DIMACS reader expects a single `p cnf` header and a clause count that
  matches the body.
- The graph-colouring generator uses rejection sampling and is intended for
  small and medium instances.

Planned work is tracked in [docs/roadmap.md](docs/roadmap.md).

## License

MIT License. See [LICENSE](LICENSE).

Copyright (c) 2026 Flint contributors.
