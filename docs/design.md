# Design

Flint is a single-threaded CDCL solver core wrapped by a small command-line
program. This document describes the invariants that hold inside the core and
the data structures that support them. It is meant for readers who want to
modify the solver or verify its reasoning.

## Literal encoding

Variables are numbered from zero internally. DIMACS input and output use
one-based variables, and the conversion happens only at those boundaries.

A literal is a signed 32-bit integer:

```
positive v  ->  2 * v
negative v  ->  2 * v + 1
```

The helpers in `src/lit.hpp` are `mk_lit`, `lit_var`, `lit_sign`, `lit_neg`,
`dimacs_to_lit`, and `lit_to_dimacs`. Negation is a single XOR with `1`. A
sentinel value `lit_undef = -1` marks "no literal".

## Formula

`Formula` holds the variable count and a vector of clauses. Every clause stored
in a `Formula` that comes from `parse_dimacs` is checked but not necessarily
canonicalized. `canonicalize_clause` sorts a clause, removes duplicates, and
returns `false` for a tautology, which the caller drops. `verify_model` checks a
complete assignment against the formula.

## Clause arena

Clauses that participate in search live in two vectors:

- `arena_`: a flat `std::vector<Lit>` containing the literals of every clause.
- `clauses_`: a `std::vector<Clause>` of metadata. Each entry stores a 64-bit
  `offset` into `arena_`, a 32-bit `size`, activity, LBD, and `learnt` and
  `deleted` flags.

For a clause of size two or more, the first two literals at `offset` and
`offset + 1` are its watched literals. Propagation is allowed to swap literals
inside a clause; the set of literals never changes. Unit clauses are kept in a
separate `units_` vector, and the empty clause sets an `ok_` flag to false.

A reference (`CRef`) is the index of a clause in `clauses_`. The sentinel
`kCRefUndef` marks "no reason".

## Assignment state

For each variable the solver stores:

- `assigns_`: `-1` unassigned, `0` false, `1` true.
- `level_`: decision level of the assignment.
- `reason_`: `CRef` of the clause that implied it, or `kCRefUndef`.
- `polarity_`: saved phase, updated when assignments are undone.

The trail is `trail_`, a list of literals in assignment order. `trail_limits_`
records the trail size at the start of each decision level, so
`decision_level()` is `trail_limits_.size()`. `propagation_head_` marks the first
literal that has not yet been propagated.

`enqueue` assigns a literal and attaches a reason. `cancel_until(level)` undoes
all assignments above `level` and restores saved phases.

## Propagation

`propagate` walks the trail from `propagation_head_` to the end. For each newly
true literal it looks at the clauses watching its negation. If the other watch
is already true, the clause is left alone. Otherwise the solver searches the
remaining literals for one that is not false and moves the watch to it. If no
such literal exists, the clause is either unit (the other watch is enqueued) or
conflicting (the clause reference is returned).

Conflict handling stops propagation early, so the caller sees the first conflict
at the current decision level.

## Conflict analysis

`analyze` implements the standard first-UIP scheme:

1. Start from the conflicting clause.
2. Accumulate literals whose variables are seen for the first time at the
   current decision level, and collect the rest in the learned clause.
3. Walk the trail backwards until the number of current-level literals drops to
   one; that literal is the first UIP.
4. Place the negation of the UIP at position zero of the learned clause.
5. Optionally minimize the clause with `lit_redundant`, which performs a
   recursive check over reasons and uses the abstract-level bit mask to prune
   impossible merges.
6. Choose the highest remaining decision level as the backtrack level and place
   its literal at position one so it becomes the second watch.

The LBD is computed as the number of distinct decision levels in the learned
clause.

## Decisions, restarts, and reduction

`pick_branch` uses a binary heap ordered by VSIDS activity. Activity is bumped
during analysis and rescaled when it grows too large. A small random-variable
frequency can override the heap; it is disabled by default and is used by some
portfolio workers.

Restarts cancel back to the base level and follow a Luby sequence by default.
After a restart, if the number of learned clauses exceeds `max_learnts_`, the
solver reduces the database. Candidates are learned clauses of size greater
than two with LBD greater than two that are not currently a reason. They are
sorted by descending LBD and ascending activity, and a prefix is marked deleted.
Deletion is finalized by `garbage_collect`, which compacts the arena, remaps
reason references, and rebuilds the watch lists.

## Assumptions

`solve(assumptions)` stores the assumptions and establishes a base level.
`reapply_assumptions` runs after a conflict backtracks below that base level. It
walks the assumptions in order:

- Already true: skip.
- Unassigned: open a decision level and enqueue it.
- False: run `analyze_final` to extract a subset of the assumptions that implies
  the conflict, store it as the unsat core, and return unsatisfiable.

`analyze_final` walks the trail backwards from the false assumption, expanding
reason clauses, and keeps only decision literals that are assumptions. The core
is therefore a subset of the assumptions and is unsatisfiable together with the
formula.

## Portfolio

`solve_portfolio` starts one independent solver per worker. Workers differ in
variable decay, restart schedule, random-variable frequency, initial phase, and
seed. They share only an atomic stop flag. The first worker to prove
satisfiability or unsatisfiability sets the result; the others stop at their next
abort check.

Because the workers do not share clauses or proofs, portfolio mode does not
produce a single DRAT proof. It also does not support assumptions yet.

## Determinism

The solver uses SplitMix64 for all randomness. Given the same formula, seed, and
configuration, a single worker is deterministic. The generators use the same
algorithm, so an instance can be reproduced exactly from its kind and seed.

Portfolio timing is inherently non-deterministic because workers race, but the
satisfiability answer must agree across workers. Setting `PortfolioOptions::
deterministic` forces a single worker when reproducibility matters.
