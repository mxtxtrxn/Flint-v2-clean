#pragma once

#include <cstdint>

namespace flint {

/// A literal is encoded as twice the zero based variable index plus one bit for
/// the sign. Positive literal `v` is `2*v`, negative literal is `2*v + 1`.
using Lit = std::int32_t;
using Var = std::int32_t;

constexpr Lit lit_undef = -1;

constexpr Lit mk_lit(Var var, bool negative) {
  return static_cast<Lit>(var * 2 + (negative ? 1 : 0));
}

constexpr Var lit_var(Lit lit) { return lit >> 1; }

constexpr bool lit_sign(Lit lit) { return (lit & 1) != 0; }

constexpr Lit lit_neg(Lit lit) { return lit ^ 1; }

/// Converts a DIMACS literal (one based, signed) to the internal encoding.
constexpr Lit dimacs_to_lit(int dimacs) {
  const int magnitude = dimacs < 0 ? -dimacs : dimacs;
  return mk_lit(magnitude - 1, dimacs < 0);
}

/// Converts an internal literal back to the DIMACS representation.
constexpr int lit_to_dimacs(Lit lit) {
  return lit_sign(lit) ? -(lit_var(lit) + 1) : (lit_var(lit) + 1);
}

}  // namespace flint
