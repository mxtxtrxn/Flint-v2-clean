#include "dimacs.hpp"

#include <cctype>
#include <fstream>
#include <sstream>

namespace flint {
namespace {

ParseResult error_result(std::string message) {
  ParseResult result;
  result.ok = false;
  result.error = std::move(message);
  return result;
}

bool is_blank(const std::string& line) {
  for (char c : line) {
    if (!std::isspace(static_cast<unsigned char>(c))) return false;
  }
  return true;
}

}  // namespace

ParseResult parse_dimacs(std::istream& input) {
  Formula formula;
  int num_vars = -1;
  int declared_clauses = -1;
  int parsed_clauses = 0;
  std::vector<Lit> current;

  std::string line;
  while (std::getline(input, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (is_blank(line)) continue;

    std::size_t start = 0;
    while (start < line.size() &&
           std::isspace(static_cast<unsigned char>(line[start]))) {
      ++start;
    }
    const char first = line[start];

    if (first == 'c') continue;
    if (first == '%') break;

    if (first == 'p') {
      if (num_vars >= 0) return error_result("duplicate problem line");
      std::istringstream header(line.substr(start + 1));
      std::string kind;
      int vars = 0;
      int clauses = 0;
      if (!(header >> kind >> vars >> clauses) || kind != "cnf") {
        return error_result("expected 'p cnf <variables> <clauses>'");
      }
      if (vars < 0 || clauses < 0) {
        return error_result("problem line declares a negative count");
      }
      num_vars = vars;
      declared_clauses = clauses;
      continue;
    }

    std::istringstream tokens(line.substr(start));
    long long value = 0;
    while (tokens >> value) {
      if (value == 0) {
        formula.clauses.push_back(std::move(current));
        current.clear();
        ++parsed_clauses;
        continue;
      }
      if (num_vars < 0) {
        return error_result("clause appears before the problem line");
      }
      if (value > num_vars || value < -static_cast<long long>(num_vars)) {
        return error_result("literal " + std::to_string(value) +
                            " is outside the declared variable range");
      }
      current.push_back(dimacs_to_lit(static_cast<int>(value)));
    }
    if (!tokens.eof()) {
      return error_result("invalid token in clause");
    }
  }

  if (num_vars < 0) return error_result("missing 'p cnf' problem line");
  if (!current.empty()) {
    return error_result("last clause is not terminated by 0");
  }
  if (parsed_clauses != declared_clauses) {
    return error_result("problem line declares " +
                        std::to_string(declared_clauses) + " clauses but the file has " +
                        std::to_string(parsed_clauses));
  }

  formula.num_vars = num_vars;
  ParseResult result;
  result.ok = true;
  result.formula = std::move(formula);
  return result;
}

ParseResult load_dimacs(const std::string& path) {
  std::ifstream input(path);
  if (!input) {
    return error_result("cannot open file: " + path);
  }
  return parse_dimacs(input);
}

void write_dimacs(std::ostream& output, const Formula& formula) {
  output << "p cnf " << formula.num_vars << ' ' << formula.clauses.size() << '\n';
  for (const auto& clause : formula.clauses) {
    for (Lit lit : clause) {
      output << lit_to_dimacs(lit) << ' ';
    }
    output << "0\n";
  }
}

}  // namespace flint
