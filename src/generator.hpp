#pragma once

#include <cstdint>

#include "formula.hpp"

namespace flint {

/// A deterministic SplitMix64 generator. Every dataset in the project is
/// produced from a seed, so no input file has to be stored in the repository.
class SplitMix64 {
 public:
  explicit SplitMix64(std::uint64_t seed) : state_(seed) {}
  std::uint64_t next();
  std::uint64_t below(std::uint64_t bound);

 private:
  std::uint64_t state_;
};

/// Random 3-SAT with `clauses` clauses over `variables` variables. Each clause
/// uses three distinct variables and a random sign per literal.
Formula generate_3sat(int variables, int clauses, std::uint64_t seed);

/// Pigeonhole principle with `holes` holes and `holes + 1` pigeons. The result
/// is unsatisfiable for every positive hole count.
Formula generate_pigeonhole(int holes, std::uint64_t seed);

/// A random graph colouring instance: `nodes` vertices, `colors` colours and
/// `edges` random distinct edges. The instance is not guaranteed to be
/// satisfiable; that depends on the graph and the colour count.
Formula generate_coloring(int nodes, int colors, int edges, std::uint64_t seed);

}  // namespace flint
