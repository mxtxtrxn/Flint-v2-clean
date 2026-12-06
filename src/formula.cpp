#include "formula.hpp"

#include <algorithm>

namespace flint {

bool canonicalize_clause(std::vector<Lit>& clause) {
  if (clause.size() > 1) {
    std::sort(clause.begin(), clause.end());
    clause.erase(std::unique(clause.begin(), clause.end()), clause.end());
  }
  for (std::size_t i = 1; i < clause.size(); ++i) {
    if (lit_var(clause[i - 1]) == lit_var(clause[i]) &&
        clause[i - 1] != clause[i]) {
      return false;
    }
  }
  return true;
}

void canonicalize_formula(Formula& formula) {
  std::vector<std::vector<Lit>> kept;
  kept.reserve(formula.clauses.size());
  for (auto& clause : formula.clauses) {
    if (canonicalize_clause(clause)) {
      kept.push_back(std::move(clause));
    }
  }
  formula.clauses = std::move(kept);
}

bool verify_model(const Formula& formula,
                  const std::vector<std::int8_t>& model) {
  if (static_cast<int>(model.size()) != formula.num_vars) return false;
  for (const auto& clause : formula.clauses) {
    bool satisfied = false;
    for (Lit lit : clause) {
      const int var = lit_var(lit);
      if (var < 0 || var >= formula.num_vars) return false;
      bool value = model[static_cast<std::size_t>(var)] != 0;
      if (lit_sign(lit)) value = !value;
      if (value) {
        satisfied = true;
        break;
      }
    }
    if (!satisfied) return false;
  }
  return true;
}

}  // namespace flint
