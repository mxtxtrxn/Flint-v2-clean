# Roadmap

The items below are ordered roughly by expected value. They describe possible
directions, not commitments or dates.

## Solver

- Share unit and short learned clauses between portfolio workers through a
  bounded, locked queue. The current workers are fully independent.
- Add LBD-based restart policies alongside the existing Luby schedule.
- Adopt tiered clause retention instead of sorting the whole learned database on
  every reduction.
- Add inprocessing: clause vivification, subsumption, and variable elimination.
- Improve phase saving and initial polarity selection from problem structure.
- Measure and document the search heuristics against a standard benchmark set.

## Proofs

- Support RAT additions in the checker so it can consume proofs from external
  DRAT producers, not only Flint.
- Produce a single proof in portfolio mode. This requires either a merged proof
  log or a designated proof-producing worker.
- Stream and compress proof output instead of buffering it in memory.
- Add an option to check a proof with a strict forward RUP pass and a separate
  backward pass for diagnostics.

## Engineering

- Add continuous integration that builds and tests on Linux with GCC and Clang.
- Add a sanitizer build (`-fsanitize=address,undefined`) to the test matrix.
- Add differential fuzzing against a second solver on small random instances.
- Publish a reproducible benchmark script that regenerates every instance from
  its seed.
- Provide a small embedding example that links `flint_core` directly.

## Interface

- Expose solver statistics and configuration through a stable documented API.
- Add a `--dimacs` style output mode for model-only consumers.
- Add JSON output for automation.
- Document the internal invariants that a port must preserve.

## Non-goals

- No graphical interface, game engine, or simulation component.
- No mandatory third-party dependencies.
- No dataset or generated instance is checked into the repository; instances are
  always regenerated from a seed.
