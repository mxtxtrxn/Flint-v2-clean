# Proof format

Flint writes proofs in the DRAT line format but restricts itself to reverse unit
propagation (RUP). The companion checker therefore implements only the RUP rule
and never accepts a RAT step. A proof emitted by Flint can still be read by a
full DRAT checker, because every RUP step is also a valid DRAT step.

## Lines

A proof is a sequence of lines:

```
c an optional comment
1 -2 3 0
d 1 -2 3 0
0
```

- A line without a prefix is a clause addition. It lists DIMACS literals and is
  terminated by `0`.
- A line beginning with `d` (followed by whitespace) is a clause deletion, also
  terminated by `0`.
- Lines beginning with `c` are comments.
- Blank lines are ignored.

A literal `v` refers to variable `v`; `-v` refers to its negation. Literals must
be within the variable range declared by the formula.

## Checking a step

Let `F` be the formula plus every clause that has been added and not subsequently
deleted. An added clause `C` is accepted when

```
F and the negation of every literal in C
```

propagates to a conflict using unit propagation alone. In other words, `C` must
be a reverse unit propagation (RUP) consequence of `F`.

The checker does not trust or reuse the solver's internal state. It maintains its
own clause database, its own two-watched-literal propagation, and its own
assignment stack, and it resets the temporary assumptions after every step.

A deletion removes one stored clause that is equal to the deleted clause as a
set of literals. Literal order is irrelevant because clauses are canonicalized:
literals are sorted, duplicate literals are removed, and a clause containing a
literal together with its negation is a tautology and is dropped from the
formula. Deleting a tautology is an error. Deleting a clause that is not present
is an error.

The proof is accepted only if, after its last line, the empty clause is present
either in the original formula or among the additions.

## Canonicalization

Both the solver and the checker canonicalize clauses before reasoning about
them:

1. Sort the literals.
2. Remove duplicate literals.
3. If a variable and its negation both occur, the clause is a tautology and is
   discarded.

Canonicalization happens at the DIMACS and proof boundaries. The watched-literal
propagation may reorder the literals of a stored clause internally, so the
checker keeps a separate canonical key for matching deletions.

## What Flint emits

- Every learned clause is appended as an addition before it is used.
- Learned unit clauses are additions like any other clause.
- When learned-clause reduction removes a clause from the database, a matching
  deletion is logged first.
- When the solver derives a conflict at decision level zero, it appends the empty
  clause `0`.

Proof logging is only enabled without assumptions and with a single worker. The
current portfolio solver does not merge the proofs of its workers, so:

```sh
flint solve instance.cnf --proof instance.drat --threads 1
```

is the supported form. The `--check` flag runs the checker immediately after the
solve and reports the number of additions, deletions, and RUP checks.

## Limitations

- RAT additions are not implemented by the checker.
- The checker is a verifier, not a proof producer.
- There is no proof compression or binary format.
- A proof file is plain text and may be large for long runs; the writer buffers
  output in memory before flushing to disk.
