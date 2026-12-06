#include "generator.hpp"

#include <algorithm>
#include <set>
#include <utility>

namespace flint {

std::uint64_t SplitMix64::next() {
  state_ += 0x9E3779B97F4A7C15ull;
  std::uint64_t value = state_;
  value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
  value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
  return value ^ (value >> 31);
}

std::uint64_t SplitMix64::below(std::uint64_t bound) {
  return bound == 0 ? 0 : next() % bound;
}

Formula generate_3sat(int variables, int clauses, std::uint64_t seed) {
  Formula formula;
  formula.num_vars = std::max(0, variables);
  // Three distinct variables are required per clause, so fewer than three
  // variables cannot carry a 3-SAT instance. Return the empty (trivially
  // satisfiable) formula instead of looping forever looking for a third one.
  if (formula.num_vars < 3) {
    return formula;
  }

  SplitMix64 random(seed);
  formula.clauses.reserve(static_cast<std::size_t>(std::max(0, clauses)));
  for (int index = 0; index < clauses; ++index) {
    std::vector<Lit> clause;
    clause.reserve(3);
    while (clause.size() < 3) {
      const Var candidate =
          static_cast<Var>(random.below(static_cast<std::uint64_t>(formula.num_vars)));
      bool used = false;
      for (Lit literal : clause) {
        if (lit_var(literal) == candidate) {
          used = true;
          break;
        }
      }
      if (used) continue;
      clause.push_back(mk_lit(candidate, (random.next() & 1) == 1));
    }
    formula.clauses.push_back(std::move(clause));
  }
  return formula;
}

Formula generate_pigeonhole(int holes, std::uint64_t seed) {
  (void)seed;
  Formula formula;
  if (holes <= 0) {
    formula.num_vars = 0;
    formula.clauses.push_back({});
    return formula;
  }

  const int pigeons = holes + 1;
  formula.num_vars = pigeons * holes;
  auto variable = [holes](int pigeon, int hole) {
    return static_cast<Var>(pigeon * holes + hole);
  };

  for (int pigeon = 0; pigeon < pigeons; ++pigeon) {
    std::vector<Lit> at_least_one;
    at_least_one.reserve(static_cast<std::size_t>(holes));
    for (int hole = 0; hole < holes; ++hole) {
      at_least_one.push_back(mk_lit(variable(pigeon, hole), false));
    }
    formula.clauses.push_back(std::move(at_least_one));
  }

  for (int pigeon = 0; pigeon < pigeons; ++pigeon) {
    for (int first = 0; first < holes; ++first) {
      for (int second = first + 1; second < holes; ++second) {
        formula.clauses.push_back(
            {mk_lit(variable(pigeon, first), true),
             mk_lit(variable(pigeon, second), true)});
      }
    }
  }

  for (int hole = 0; hole < holes; ++hole) {
    for (int first = 0; first < pigeons; ++first) {
      for (int second = first + 1; second < pigeons; ++second) {
        formula.clauses.push_back(
            {mk_lit(variable(first, hole), true),
             mk_lit(variable(second, hole), true)});
      }
    }
  }

  return formula;
}

Formula generate_coloring(int nodes, int colors, int edges,
                          std::uint64_t seed) {
  Formula formula;
  if (nodes <= 0 || colors <= 0) {
    return formula;
  }
  formula.num_vars = nodes * colors;
  auto variable = [colors](int node, int color) {
    return static_cast<Var>(node * colors + color);
  };

  for (int node = 0; node < nodes; ++node) {
    std::vector<Lit> at_least_one;
    at_least_one.reserve(static_cast<std::size_t>(colors));
    for (int color = 0; color < colors; ++color) {
      at_least_one.push_back(mk_lit(variable(node, color), false));
    }
    formula.clauses.push_back(std::move(at_least_one));

    for (int first = 0; first < colors; ++first) {
      for (int second = first + 1; second < colors; ++second) {
        formula.clauses.push_back(
            {mk_lit(variable(node, first), true),
             mk_lit(variable(node, second), true)});
      }
    }
  }

  SplitMix64 random(seed);
  std::set<std::pair<int, int>> chosen;
  const int maximum_edges = nodes * (nodes - 1) / 2;
  const int wanted = std::min(std::max(0, edges), maximum_edges);
  while (static_cast<int>(chosen.size()) < wanted) {
    const int first = static_cast<int>(
        random.below(static_cast<std::uint64_t>(nodes)));
    const int second = static_cast<int>(
        random.below(static_cast<std::uint64_t>(nodes)));
    if (first == second) continue;
    chosen.emplace(std::min(first, second), std::max(first, second));
  }

  for (const auto& edge : chosen) {
    for (int color = 0; color < colors; ++color) {
      formula.clauses.push_back({mk_lit(variable(edge.first, color), true),
                                 mk_lit(variable(edge.second, color), true)});
    }
  }

  return formula;
}

}  // namespace flint
