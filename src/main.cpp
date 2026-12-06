#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "dimacs.hpp"
#include "drat.hpp"
#include "formula.hpp"
#include "generator.hpp"
#include "solver.hpp"

namespace {

using flint::Formula;
using flint::Lit;
using flint::Status;

struct Options {
  std::map<std::string, std::string> values;

  bool has(const std::string& key) const { return values.count(key) != 0; }

  std::string get(const std::string& key, const std::string& fallback) const {
    const auto found = values.find(key);
    return found == values.end() ? fallback : found->second;
  }

  std::string required(const std::string& key) const {
    const auto found = values.find(key);
    if (found == values.end() || found->second.empty()) {
      std::cerr << "error: --" << key << " is required\n";
      std::exit(2);
    }
    return found->second;
  }

  long long integer(const std::string& key, long long fallback) const {
    const auto found = values.find(key);
    if (found == values.end()) return fallback;
    try {
      return std::stoll(found->second);
    } catch (...) {
      std::cerr << "error: --" << key << " expects an integer\n";
      std::exit(2);
    }
  }

  double real(const std::string& key, double fallback) const {
    const auto found = values.find(key);
    if (found == values.end()) return fallback;
    try {
      return std::stod(found->second);
    } catch (...) {
      std::cerr << "error: --" << key << " expects a number\n";
      std::exit(2);
    }
  }
};

Options parse_options(const std::vector<std::string>& args, std::size_t start) {
  Options options;
  std::size_t index = start;
  while (index < args.size()) {
    const std::string& token = args[index];
    if (token.rfind("--", 0) != 0) {
      std::cerr << "error: unexpected argument '" << token << "'\n";
      std::exit(2);
    }
    const std::string key = token.substr(2);
    if (index + 1 < args.size() && args[index + 1].rfind("--", 0) != 0) {
      options.values[key] = args[index + 1];
      index += 2;
    } else {
      options.values[key] = "";
      index += 1;
    }
  }
  return options;
}

double seconds_since(const std::chrono::steady_clock::time_point& start) {
  return std::chrono::duration<double>(std::chrono::steady_clock::now() - start)
      .count();
}

const char* status_text(Status status) {
  switch (status) {
    case Status::Sat:
      return "SATISFIABLE";
    case Status::Unsat:
      return "UNSATISFIABLE";
    default:
      return "UNKNOWN";
  }
}

void print_usage() {
  std::cout
      << "flint - CDCL SAT solver with RUP proofs\n"
      << "\n"
      << "Usage:\n"
      << "  flint solve <file.cnf> [--proof FILE] [--check] [--threads N]\n"
      << "                         [--seed N] [--timeout SEC]\n"
      << "                         [--assume \"1 -3 ...\"] [--core]\n"
      << "  flint check <file.cnf> <proof.drat>\n"
      << "  flint stats <file.cnf>\n"
      << "  flint gen 3sat  --out FILE --vars N --clauses M [--seed N]\n"
      << "  flint gen php   --out FILE --holes N [--seed N]\n"
      << "  flint gen color --out FILE --nodes N --colors K --edges M [--seed N]\n"
      << "  flint bench [--threads N] [--seed N]\n";
}

Formula load_or_exit(const std::string& path) {
  flint::ParseResult parsed = flint::load_dimacs(path);
  if (!parsed.ok) {
    std::cerr << "error: " << parsed.error << "\n";
    std::exit(2);
  }
  return std::move(parsed.formula);
}

std::vector<Lit> parse_assumptions(const std::string& text, int num_vars) {
  std::vector<Lit> assumptions;
  std::istringstream tokens(text);
  long long value = 0;
  while (tokens >> value) {
    if (value == 0 || value > num_vars || value < -num_vars) {
      std::cerr << "error: assumption '" << value
                << "' is outside the variable range\n";
      std::exit(2);
    }
    assumptions.push_back(flint::dimacs_to_lit(static_cast<int>(value)));
  }
  if (!tokens.eof()) {
    std::cerr << "error: --assume expects a list of DIMACS literals\n";
    std::exit(2);
  }
  return assumptions;
}

void print_model(const std::vector<std::int8_t>& model) {
  std::cout << "v";
  for (std::size_t index = 0; index < model.size(); ++index) {
    std::cout << ' '
              << (model[index] != 0 ? static_cast<long long>(index) + 1
                                    : -(static_cast<long long>(index) + 1));
  }
  std::cout << '\n';
}

int command_generate(const std::vector<std::string>& args) {
  if (args.size() < 2) {
    std::cerr << "error: gen needs a kind: 3sat, php or color\n";
    return 2;
  }
  const std::string kind = args[1];
  const Options options = parse_options(args, 2);
  const std::string path = options.required("out");
  const std::uint64_t seed =
      static_cast<std::uint64_t>(options.integer("seed", 1));

  Formula formula;
  if (kind == "3sat") {
    formula = flint::generate_3sat(
        static_cast<int>(options.integer("vars", 100)),
        static_cast<int>(options.integer("clauses", 426)), seed);
  } else if (kind == "php") {
    formula = flint::generate_pigeonhole(
        static_cast<int>(options.integer("holes", 7)), seed);
  } else if (kind == "color") {
    formula = flint::generate_coloring(
        static_cast<int>(options.integer("nodes", 40)),
        static_cast<int>(options.integer("colors", 4)),
        static_cast<int>(options.integer("edges", 200)), seed);
  } else {
    std::cerr << "error: unknown generator '" << kind << "'\n";
    return 2;
  }

  std::ofstream output(path);
  if (!output) {
    std::cerr << "error: cannot write " << path << "\n";
    return 2;
  }
  flint::write_dimacs(output, formula);
  std::cout << "wrote " << formula.num_vars << " variables and "
            << formula.clauses.size() << " clauses to " << path << "\n";
  return 0;
}

int command_stats(const std::vector<std::string>& args) {
  if (args.size() < 2) {
    std::cerr << "error: stats needs a file\n";
    return 2;
  }
  const Formula formula = load_or_exit(args[1]);
  std::size_t literals = 0;
  std::size_t units = 0;
  std::size_t binary = 0;
  std::size_t empty = 0;
  std::size_t largest = 0;
  for (const auto& clause : formula.clauses) {
    literals += clause.size();
    if (clause.empty()) ++empty;
    if (clause.size() == 1) ++units;
    if (clause.size() == 2) ++binary;
    largest = std::max(largest, clause.size());
  }
  std::cout << "variables  " << formula.num_vars << "\n";
  std::cout << "clauses    " << formula.clauses.size() << "\n";
  std::cout << "literals   " << literals << "\n";
  std::cout << "unit       " << units << "\n";
  std::cout << "binary     " << binary << "\n";
  std::cout << "empty      " << empty << "\n";
  std::cout << "max length " << largest << "\n";
  return 0;
}

int command_solve(const std::vector<std::string>& args) {
  if (args.size() < 2) {
    std::cerr << "error: solve needs a file\n";
    return 2;
  }
  const Formula formula = load_or_exit(args[1]);
  const Options options = parse_options(args, 2);
  const int threads =
      std::max(1, static_cast<int>(options.integer("threads", 1)));
  const std::uint64_t seed =
      static_cast<std::uint64_t>(options.integer("seed", 1));
  const double timeout = options.real("timeout", 0.0);
  const bool want_check = options.has("check");
  const std::string proof_path = options.get("proof", "");
  const std::string assumption_text = options.get("assume", "");

  std::vector<Lit> assumptions;
  if (!assumption_text.empty()) {
    assumptions = parse_assumptions(assumption_text, formula.num_vars);
  }
  if (!proof_path.empty() && !assumptions.empty()) {
    std::cerr << "error: --proof is only available without assumptions\n";
    return 2;
  }
  if (!proof_path.empty() && threads != 1) {
    std::cerr << "error: --proof requires --threads 1\n";
    return 2;
  }
  if (!assumptions.empty() && threads != 1) {
    std::cerr << "error: --assume requires --threads 1\n";
    return 2;
  }

  const auto started = std::chrono::steady_clock::now();

  if (threads > 1) {
    flint::PortfolioOptions portfolio;
    portfolio.threads = threads;
    portfolio.seed = seed;
    portfolio.timeout_seconds = timeout;
    const flint::PortfolioResult result =
        flint::solve_portfolio(formula, portfolio);

    std::cout << "s " << status_text(result.status) << "\n";
    if (result.status == Status::Sat) {
      print_model(result.model);
      if (want_check && !flint::verify_model(formula, result.model)) {
        std::cout << "c model verification failed\n";
        return 1;
      }
      if (want_check) std::cout << "c model verified\n";
    } else if (result.status == Status::Unsat) {
      if (want_check) {
        std::cout << "c no proof was produced by a portfolio run\n";
      }
    }
    std::cout << "c threads " << result.threads_used << " winner "
              << result.winner << "\n";
    std::cout << "c time " << result.seconds << "s\n";
    std::cout << "c decisions " << result.stats.decisions << " conflicts "
              << result.stats.conflicts << " propagations "
              << result.stats.propagations << "\n";
    return result.status == Status::Sat
               ? 10
               : (result.status == Status::Unsat ? 20 : 0);
  }

  flint::SolverConfig config;
  config.seed = seed;
  config.time_limit_seconds = timeout;
  flint::Solver solver(formula.num_vars, config);

  flint::DratWriter proof;
  if (!proof_path.empty()) {
    if (!proof.open(proof_path)) {
      std::cerr << "error: cannot write proof to " << proof_path << "\n";
      return 2;
    }
    solver.set_proof(&proof);
  }

  for (const auto& clause : formula.clauses) solver.add_clause(clause);
  const Status status = solver.solve(assumptions);
  const double elapsed = seconds_since(started);

  std::cout << "s " << status_text(status) << "\n";
  if (status == Status::Sat) {
    print_model(solver.model());
    if (want_check && !flint::verify_model(formula, solver.model())) {
      std::cout << "c model verification failed\n";
      return 1;
    }
    if (want_check) std::cout << "c model verified\n";
  } else if (status == Status::Unsat && !assumptions.empty() &&
             options.has("core")) {
    std::cout << "c core";
    for (Lit literal : solver.unsat_core()) {
      std::cout << ' ' << flint::lit_to_dimacs(literal);
    }
    std::cout << "\n";
  }

  if (status == Status::Unsat && !proof_path.empty()) {
    proof.flush();
    if (want_check) {
      const flint::ProofCheck check = flint::check_proof(formula, proof_path);
      if (!check.ok) {
        std::cout << "c proof verification failed: " << check.error << "\n";
        return 1;
      }
      std::cout << "c proof verified: " << check.additions << " additions, "
                << check.deletions << " deletions, " << check.rup_checks
                << " RUP checks\n";
    }
  } else if (status == Status::Unsat && want_check && assumptions.empty()) {
    std::cout << "c no proof file was given, nothing to verify\n";
  }

  const flint::SolveStats& stats = solver.stats();
  std::cout << "c time " << elapsed << "s\n";
  std::cout << "c decisions " << stats.decisions << " conflicts "
            << stats.conflicts << " propagations " << stats.propagations
            << "\n";
  std::cout << "c learnt " << stats.learnt << " removed " << stats.removed
            << " restarts " << stats.restarts << " reductions "
            << stats.reductions << "\n";

  return status == Status::Sat ? 10 : (status == Status::Unsat ? 20 : 0);
}

int command_check(const std::vector<std::string>& args) {
  if (args.size() < 3) {
    std::cerr << "error: check needs a formula and a proof\n";
    return 2;
  }
  const Formula formula = load_or_exit(args[1]);
  const flint::ProofCheck result = flint::check_proof(formula, args[2]);
  if (!result.ok) {
    std::cout << "s PROOF INVALID\n";
    std::cout << "c " << result.error << "\n";
    return 1;
  }
  std::cout << "s PROOF VALID\n";
  std::cout << "c additions " << result.additions << "\n";
  std::cout << "c deletions " << result.deletions << "\n";
  std::cout << "c rup checks " << result.rup_checks << "\n";
  std::cout << "c time " << result.seconds << "s\n";
  return 0;
}

struct BenchCase {
  std::string name;
  Formula formula;
};

int command_bench(const std::vector<std::string>& args) {
  const Options options = parse_options(args, 1);
  int threads = static_cast<int>(options.integer("threads", 4));
  threads = std::max(1, threads);
  const std::uint64_t seed =
      static_cast<std::uint64_t>(options.integer("seed", 1));

  std::vector<BenchCase> cases;
  cases.push_back({"3sat-200", flint::generate_3sat(200, 852, seed)});
  cases.push_back({"php-7", flint::generate_pigeonhole(7, seed)});
  cases.push_back({"color-30", flint::generate_coloring(30, 4, 120, seed)});

  std::cout << "threads " << threads << " seed " << seed << "\n\n";
  std::cout << "case        mode  result  time    conflicts  propagations\n";

  std::vector<int> modes{1};
  if (threads > 1) modes.push_back(threads);

  for (const BenchCase& item : cases) {
    for (int mode : modes) {
      flint::PortfolioOptions portfolio;
      portfolio.threads = mode;
      portfolio.seed = seed;
      const flint::PortfolioResult result =
          flint::solve_portfolio(item.formula, portfolio);

      bool model_ok = true;
      if (result.status == Status::Sat) {
        model_ok = flint::verify_model(item.formula, result.model);
      }

      std::cout << item.name;
      for (int padding = static_cast<int>(item.name.size()); padding < 11;
           ++padding) {
        std::cout << ' ';
      }
      std::cout << (mode == 1 ? "1    " : "N    ")
                << status_text(result.status) << "  ";
      std::cout.setf(std::ios::fixed);
      std::cout.precision(3);
      std::cout << result.seconds << "  ";
      std::cout.unsetf(std::ios::fixed);
      std::cout << result.stats.conflicts << "  " << result.stats.propagations
                << (model_ok ? "" : "  INVALID MODEL") << "\n";
      if (!model_ok) return 1;
    }
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> args;
  args.reserve(static_cast<std::size_t>(argc > 0 ? argc - 1 : 0));
  for (int index = 1; index < argc; ++index) args.emplace_back(argv[index]);

  if (args.empty()) {
    print_usage();
    return 0;
  }

  const std::string command = args.front();
  if (command == "solve") return command_solve(args);
  if (command == "check") return command_check(args);
  if (command == "stats") return command_stats(args);
  if (command == "gen") return command_generate(args);
  if (command == "bench") return command_bench(args);
  if (command == "help" || command == "--help" || command == "-h") {
    print_usage();
    return 0;
  }

  std::cerr << "error: unknown command '" << command << "'\n";
  print_usage();
  return 2;
}
