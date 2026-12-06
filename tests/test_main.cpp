#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "dimacs.hpp"
#include "drat.hpp"
#include "formula.hpp"
#include "generator.hpp"
#include "lit.hpp"
#include "solver.hpp"

namespace {

int g_checks = 0;
int g_failures = 0;

void report(bool condition, const char* text, const char* file, int line) {
  ++g_checks;
  if (!condition) {
    ++g_failures;
    std::cerr << file << ':' << line << "  failed: " << text << '\n';
  }
}

#define CHECK(condition) report((condition), #condition, __FILE__, __LINE__)

using flint::Formula;
using flint::Lit;
using flint::Status;

std::filesystem::path temp_file(const std::string& name) {
  return std::filesystem::temp_directory_path() / ("flint-test-" + name);
}

void test_literals() {
  const Lit positive = flint::dimacs_to_lit(3);
  const Lit negative = flint::dimacs_to_lit(-3);
  CHECK(flint::lit_var(positive) == 2);
  CHECK(flint::lit_var(negative) == 2);
  CHECK(!flint::lit_sign(positive));
  CHECK(flint::lit_sign(negative));
  CHECK(flint::lit_neg(positive) == negative);
  CHECK(flint::lit_to_dimacs(positive) == 3);
  CHECK(flint::lit_to_dimacs(negative) == -3);
}

void test_canonicalization() {
  std::vector<Lit> clause = {flint::dimacs_to_lit(2), flint::dimacs_to_lit(1),
                             flint::dimacs_to_lit(2)};
  CHECK(flint::canonicalize_clause(clause));
  CHECK(clause.size() == 2);
  CHECK(clause[0] == flint::dimacs_to_lit(1));
  CHECK(clause[1] == flint::dimacs_to_lit(2));

  std::vector<Lit> tautology = {flint::dimacs_to_lit(4),
                                flint::dimacs_to_lit(-4)};
  CHECK(!flint::canonicalize_clause(tautology));
}

void test_parser_accepts_comments_and_terminator() {
  std::istringstream input(
      "c a comment\n"
      "p cnf 3 2\n"
      "1 -2 0 3 0\n"
      "%\n"
      "this line is ignored\n");
  const flint::ParseResult parsed = flint::parse_dimacs(input);
  CHECK(parsed.ok);
  CHECK(parsed.formula.num_vars == 3);
  CHECK(parsed.formula.clauses.size() == 2);
  CHECK(parsed.formula.clauses[0].size() == 2);
  CHECK(parsed.formula.clauses[1].size() == 1);
}

void test_parser_rejects_bad_input() {
  const auto rejects = [](const std::string& text) {
    std::istringstream input(text);
    return !flint::parse_dimacs(input).ok;
  };
  CHECK(rejects("p cnf 2 1\n1 2\n"));
  CHECK(rejects("p cnf 2 1\n1 3 0\n"));
  CHECK(rejects("1 0\n"));
  CHECK(rejects("p cnf 2 1\n1 2 0\np cnf 2 1\n"));
  CHECK(rejects("p cnf 2 2\n1 0\n"));
  CHECK(rejects("p cnf 2 1\n1 x 0\n"));
  CHECK(!rejects("p cnf 2 1\n1 0\n"));
}

void test_solver_small_sat() {
  Formula formula;
  formula.num_vars = 2;
  formula.clauses = {{flint::dimacs_to_lit(1), flint::dimacs_to_lit(2)},
                     {flint::dimacs_to_lit(-1), flint::dimacs_to_lit(2)},
                     {flint::dimacs_to_lit(1), flint::dimacs_to_lit(-2)}};
  flint::Solver solver(formula.num_vars);
  for (const auto& clause : formula.clauses) solver.add_clause(clause);
  CHECK(solver.solve() == Status::Sat);
  CHECK(flint::verify_model(formula, solver.model()));
}

void test_solver_small_unsat() {
  Formula formula;
  formula.num_vars = 1;
  formula.clauses = {{flint::dimacs_to_lit(1)},
                     {flint::dimacs_to_lit(-1)}};
  flint::Solver solver(formula.num_vars);
  for (const auto& clause : formula.clauses) solver.add_clause(clause);
  CHECK(solver.solve() == Status::Unsat);
}

void test_unit_chain() {
  Formula formula;
  formula.num_vars = 4;
  formula.clauses = {{flint::dimacs_to_lit(1)},
                     {flint::dimacs_to_lit(-1), flint::dimacs_to_lit(2)},
                     {flint::dimacs_to_lit(-2), flint::dimacs_to_lit(3)},
                     {flint::dimacs_to_lit(-3), flint::dimacs_to_lit(4)},
                     {flint::dimacs_to_lit(-4)}};
  flint::Solver solver(formula.num_vars);
  for (const auto& clause : formula.clauses) solver.add_clause(clause);
  CHECK(solver.solve() == Status::Unsat);
}

void test_pigeonhole_is_unsat() {
  const Formula formula = flint::generate_pigeonhole(4, 1);
  flint::Solver solver(formula.num_vars);
  for (const auto& clause : formula.clauses) solver.add_clause(clause);
  CHECK(solver.solve() == Status::Unsat);
}

void test_random_three_sat() {
  const Formula formula = flint::generate_3sat(60, 240, 12);
  flint::Solver solver(formula.num_vars);
  for (const auto& clause : formula.clauses) solver.add_clause(clause);
  const Status status = solver.solve();
  CHECK(status == Status::Sat || status == Status::Unsat);
  if (status == Status::Sat) {
    CHECK(flint::verify_model(formula, solver.model()));
  }
}

void test_incremental_assumptions() {
  Formula formula;
  formula.num_vars = 3;
  formula.clauses = {{flint::dimacs_to_lit(-1), flint::dimacs_to_lit(2)},
                     {flint::dimacs_to_lit(-2), flint::dimacs_to_lit(3)}};
  flint::Solver solver(formula.num_vars);
  for (const auto& clause : formula.clauses) solver.add_clause(clause);

  std::vector<Lit> impossible = {flint::dimacs_to_lit(1),
                                 flint::dimacs_to_lit(-3)};
  CHECK(solver.solve(impossible) == Status::Unsat);
  CHECK(!solver.unsat_core().empty());

  std::vector<Lit> possible = {flint::dimacs_to_lit(1),
                               flint::dimacs_to_lit(-2)};
  const Status status = solver.solve(possible);
  CHECK(status == Status::Unsat);

  std::vector<Lit> satisfiable = {flint::dimacs_to_lit(-1),
                                  flint::dimacs_to_lit(-2)};
  CHECK(solver.solve(satisfiable) == Status::Sat);
  CHECK(flint::verify_model(formula, solver.model()));
  for (Lit assumption : satisfiable) {
    const int var = flint::lit_var(assumption);
    const bool value = solver.model()[static_cast<std::size_t>(var)] != 0;
    CHECK(value != flint::lit_sign(assumption));
  }
}

void test_unsat_core() {
  Formula formula;
  formula.num_vars = 3;
  formula.clauses = {{flint::dimacs_to_lit(-1), flint::dimacs_to_lit(-2),
                      flint::dimacs_to_lit(-3)}};
  const std::vector<Lit> assumptions = {flint::dimacs_to_lit(1),
                                        flint::dimacs_to_lit(2),
                                        flint::dimacs_to_lit(3)};

  flint::Solver solver(formula.num_vars);
  for (const auto& clause : formula.clauses) solver.add_clause(clause);
  CHECK(solver.solve(assumptions) == Status::Unsat);
  CHECK(solver.unsat_core().size() == assumptions.size());

  for (Lit literal : solver.unsat_core()) {
    bool found = false;
    for (Lit assumption : assumptions) found = found || assumption == literal;
    CHECK(found);
  }

  flint::Solver core_solver(formula.num_vars);
  for (const auto& clause : formula.clauses) core_solver.add_clause(clause);
  CHECK(core_solver.solve(solver.unsat_core()) == Status::Unsat);
}

void test_proof_roundtrip() {
  const Formula formula = flint::generate_pigeonhole(4, 3);
  const std::filesystem::path path = temp_file("php4.drat");

  {
    flint::DratWriter proof;
    CHECK(proof.open(path.string()));
    flint::Solver solver(formula.num_vars);
    solver.set_proof(&proof);
    for (const auto& clause : formula.clauses) solver.add_clause(clause);
    CHECK(solver.solve() == Status::Unsat);
  }

  const flint::ProofCheck checked = flint::check_proof(formula, path.string());
  CHECK(checked.ok);
  CHECK(checked.additions > 0);
  CHECK(checked.rup_checks > 0);

  std::filesystem::remove(path);
}

void test_proof_with_deletions() {
  const Formula formula = flint::generate_pigeonhole(6, 7);
  const std::filesystem::path path = temp_file("php6-deletions.drat");

  {
    flint::DratWriter proof;
    CHECK(proof.open(path.string()));
    flint::SolverConfig config;
    config.reduce_first = 20;
    config.reduce_inc = 10;
    config.restart_first = 20;
    flint::Solver solver(formula.num_vars, config);
    solver.set_proof(&proof);
    for (const auto& clause : formula.clauses) solver.add_clause(clause);
    CHECK(solver.solve() == Status::Unsat);
    CHECK(solver.stats().removed > 0);
  }

  const flint::ProofCheck checked = flint::check_proof(formula, path.string());
  CHECK(checked.ok);
  CHECK(checked.deletions > 0);

  std::filesystem::remove(path);
}

void test_proof_rejects_unjustified_clause() {
  Formula formula;
  formula.num_vars = 2;
  formula.clauses = {{flint::dimacs_to_lit(1), flint::dimacs_to_lit(2)}};
  const std::filesystem::path path = temp_file("bad.drat");
  {
    std::ofstream output(path);
    output << "1 0\n";
  }
  const flint::ProofCheck checked = flint::check_proof(formula, path.string());
  CHECK(!checked.ok);
  std::filesystem::remove(path);
}

void test_proof_accepts_contradictory_units() {
  Formula formula;
  formula.num_vars = 1;
  formula.clauses = {{flint::dimacs_to_lit(1)},
                     {flint::dimacs_to_lit(-1)}};
  const std::filesystem::path path = temp_file("units.drat");
  {
    std::ofstream output(path);
    output << "0\n";
  }
  const flint::ProofCheck checked = flint::check_proof(formula, path.string());
  CHECK(checked.ok);
  std::filesystem::remove(path);
}

void test_reduction_and_gc() {
  const Formula formula = flint::generate_3sat(120, 520, 21);
  flint::SolverConfig config;
  config.reduce_first = 20;
  config.reduce_inc = 10;
  config.restart_first = 20;
  flint::Solver solver(formula.num_vars, config);
  for (const auto& clause : formula.clauses) solver.add_clause(clause);
  const Status status = solver.solve();
  CHECK(status == Status::Sat || status == Status::Unsat);
  if (status == Status::Sat) {
    CHECK(flint::verify_model(formula, solver.model()));
  }
  CHECK(solver.stats().reductions > 0);
}

void test_portfolio() {
  const Formula formula = flint::generate_3sat(80, 340, 5);
  flint::PortfolioOptions options;
  options.threads = 4;
  options.seed = 5;
  const flint::PortfolioResult result =
      flint::solve_portfolio(formula, options);
  CHECK(result.status == Status::Sat || result.status == Status::Unsat);
  if (result.status == Status::Sat) {
    CHECK(flint::verify_model(formula, result.model));
  }
}

void test_generator_reproducibility() {
  const Formula first = flint::generate_3sat(40, 170, 77);
  const Formula second = flint::generate_3sat(40, 170, 77);
  const Formula other = flint::generate_3sat(40, 170, 78);
  CHECK(first.clauses == second.clauses);
  CHECK(first.clauses != other.clauses);

  const Formula tiny = flint::generate_3sat(2, 10, 1);
  CHECK(tiny.num_vars == 2);
  CHECK(tiny.clauses.empty());

  const Formula empty_holes = flint::generate_pigeonhole(0, 1);
  CHECK(empty_holes.clauses.size() == 1);
  CHECK(empty_holes.clauses.front().empty());
}

}  // namespace

int main() {
  test_literals();
  test_canonicalization();
  test_parser_accepts_comments_and_terminator();
  test_parser_rejects_bad_input();
  test_solver_small_sat();
  test_solver_small_unsat();
  test_unit_chain();
  test_pigeonhole_is_unsat();
  test_random_three_sat();
  test_incremental_assumptions();
  test_unsat_core();
  test_proof_roundtrip();
  test_proof_with_deletions();
  test_proof_rejects_unjustified_clause();
  test_proof_accepts_contradictory_units();
  test_reduction_and_gc();
  test_portfolio();
  test_generator_reproducibility();

  std::cout << g_checks << " checks, " << g_failures << " failures\n";
  return g_failures == 0 ? 0 : 1;
}
