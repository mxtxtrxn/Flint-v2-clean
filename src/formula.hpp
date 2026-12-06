#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "lit.hpp"

namespace flint {

/// A CNF formula. Variables are numbered from zero internally; the DIMACS
/// representation is one based and handled at the parse and print boundaries.
struct Formula {
  int num_vars = 0;
  std::vector<std::vector<Lit>> clauses;
};

struct ParseResult {
  bool ok = false;
  std::string error;
  Formula formula;
};

/// Sorts a clause, removes duplicate literals and reports whether it survives.
/// A tautology (a literal and its negation) constrains nothing and is dropped,
/// so the function returns false for it.
bool canonicalize_clause(std::vector<Lit>& clause);

/// Applies `canonicalize_clause` to every clause, dropping the tautologies.
void canonicalize_formula(Formula& formula);

/// Returns true when `model` assigns every variable and satisfies every clause.
bool verify_model(const Formula& formula, const std::vector<std::int8_t>& model);

}  // namespace flint
