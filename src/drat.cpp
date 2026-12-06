#include "drat.hpp"

#include <chrono>
#include <cctype>
#include <sstream>

namespace flint {
namespace {

std::string trim(const std::string& text) {
  std::size_t begin = 0;
  while (begin < text.size() &&
         std::isspace(static_cast<unsigned char>(text[begin]))) {
    ++begin;
  }
  std::size_t end = text.size();
  while (end > begin &&
         std::isspace(static_cast<unsigned char>(text[end - 1]))) {
    --end;
  }
  return text.substr(begin, end - begin);
}

struct CheckClause {
  std::vector<Lit> literals;
  // Canonical form used to match deletions. `literals` is permuted by the
  // watched-literal propagation, so it cannot be used for equality directly.
  std::vector<Lit> key;
  bool deleted = false;
};

class Checker {
 public:
  explicit Checker(int num_vars)
      : num_vars_(num_vars),
        assigns_(static_cast<std::size_t>(num_vars), -1),
        watches_(static_cast<std::size_t>(num_vars) * 2) {}

  bool add_original(const std::vector<Lit>& clause, std::string& error) {
    if (clause.empty()) {
      empty_present_ = true;
      add_clause_internal(clause);
      return true;
    }
    add_clause_internal(clause);
    (void)error;
    return true;
  }

  bool add_proof(const std::vector<Lit>& clause, std::string& error) {
    if (!rup(clause)) {
      error = "an added clause is not RUP";
      return false;
    }
    if (clause.empty()) empty_present_ = true;
    add_clause_internal(clause);
    return true;
  }

  bool remove_proof(const std::vector<Lit>& clause, std::string& error) {
    if (clause.empty()) {
      if (!empty_present_) {
        error = "deletion of the empty clause which is not present";
        return false;
      }
      empty_present_ = false;
      return true;
    }
    for (std::size_t index = 0; index < database_.size(); ++index) {
      CheckClause& stored = database_[index];
      if (stored.deleted || stored.key != clause) continue;
      stored.deleted = true;
      if (clause.size() == 1) {
        for (std::size_t unit = 0; unit < units_.size(); ++unit) {
          if (units_[unit] == clause.front()) {
            units_.erase(units_.begin() + static_cast<std::ptrdiff_t>(unit));
            break;
          }
        }
      }
      return true;
    }
    error = "deletion of a clause which is not present";
    return false;
  }

  bool empty_present() const { return empty_present_; }
  std::uint64_t rup_checks() const { return rup_checks_; }

 private:
  int value(Lit literal) const {
    const std::int8_t assigned =
        assigns_[static_cast<std::size_t>(lit_var(literal))];
    if (assigned < 0) return -1;
    return lit_sign(literal) ? (assigned ? 0 : 1) : (assigned ? 1 : 0);
  }

  bool assign(Lit literal) {
    const Var var = lit_var(literal);
    const std::int8_t wanted = lit_sign(literal) ? 0 : 1;
    const std::int8_t current = assigns_[static_cast<std::size_t>(var)];
    if (current < 0) {
      assigns_[static_cast<std::size_t>(var)] = wanted;
      touched_.push_back(var);
      queue_.push_back(literal);
      return true;
    }
    return current == wanted;
  }

  void reset_assignments() {
    for (Var var : touched_) {
      assigns_[static_cast<std::size_t>(var)] = -1;
    }
    touched_.clear();
    queue_.clear();
  }

  void add_clause_internal(const std::vector<Lit>& clause) {
    const int id = static_cast<int>(database_.size());
    CheckClause stored;
    stored.literals = clause;
    stored.key = clause;
    database_.push_back(std::move(stored));
    if (clause.size() == 1) {
      units_.push_back(clause.front());
    } else if (clause.size() >= 2) {
      watches_[static_cast<std::size_t>(clause[0])].push_back(id);
      watches_[static_cast<std::size_t>(clause[1])].push_back(id);
    }
  }

  bool propagate() {
    std::size_t head = 0;
    while (head < queue_.size()) {
      const Lit assigned = queue_[head++];
      const Lit false_lit = lit_neg(assigned);
      std::vector<int>& watch = watches_[static_cast<std::size_t>(false_lit)];
      std::size_t read = 0;
      std::size_t write = 0;
      const std::size_t count = watch.size();

      while (read < count) {
        const int id = watch[read++];
        CheckClause& clause = database_[static_cast<std::size_t>(id)];
        if (clause.deleted) continue;
        std::vector<Lit>& literals = clause.literals;
        if (literals.size() < 2) continue;
        if (literals[0] == false_lit) {
          std::swap(literals[0], literals[1]);
        }
        const Lit first = literals[0];
        if (value(first) == 1) {
          watch[write++] = id;
          continue;
        }

        bool moved = false;
        for (std::size_t index = 2; index < literals.size(); ++index) {
          if (value(literals[index]) != 0) {
            std::swap(literals[1], literals[index]);
            watches_[static_cast<std::size_t>(literals[1])].push_back(id);
            moved = true;
            break;
          }
        }
        if (moved) continue;

        watch[write++] = id;
        const int first_value = value(first);
        if (first_value == 0) {
          while (read < count) {
            const int rest = watch[read++];
            if (!database_[static_cast<std::size_t>(rest)].deleted) {
              watch[write++] = rest;
            }
          }
          watch.resize(write);
          return false;
        }
        if (first_value < 0) assign(first);
      }
      watch.resize(write);
    }
    return true;
  }

  bool rup(const std::vector<Lit>& clause) {
    ++rup_checks_;
    if (empty_present_) return true;
    reset_assignments();
    for (Lit unit : units_) {
      if (!assign(unit)) {
        reset_assignments();
        return true;
      }
    }
    for (Lit literal : clause) {
      if (!assign(lit_neg(literal))) {
        reset_assignments();
        return true;
      }
    }
    const bool consistent = propagate();
    reset_assignments();
    return !consistent;
  }

  int num_vars_;
  std::vector<std::int8_t> assigns_;
  std::vector<Lit> queue_;
  std::vector<Var> touched_;
  std::vector<CheckClause> database_;
  std::vector<std::vector<int>> watches_;
  std::vector<Lit> units_;
  bool empty_present_ = false;
  std::uint64_t rup_checks_ = 0;
};

}  // namespace

DratWriter::~DratWriter() { flush(); }

bool DratWriter::open(const std::string& path) {
  out_.open(path, std::ios::binary | std::ios::trunc);
  return out_.is_open();
}

void DratWriter::write_raw(const std::string& text) {
  buffer_.append(text);
  if (buffer_.size() >= 1u << 20) {
    out_.write(buffer_.data(), static_cast<std::streamsize>(buffer_.size()));
    buffer_.clear();
  }
}

void DratWriter::write_line(bool deletion, const std::vector<Lit>& clause) {
  if (!out_.is_open()) return;
  if (deletion) write_raw("d ");
  for (Lit literal : clause) {
    write_raw(std::to_string(lit_to_dimacs(literal)));
    write_raw(" ");
  }
  write_raw("0\n");
}

void DratWriter::add(const std::vector<Lit>& clause) {
  write_line(false, clause);
}

void DratWriter::remove(const std::vector<Lit>& clause) {
  write_line(true, clause);
}

void DratWriter::add_empty() {
  if (!out_.is_open()) return;
  write_raw("0\n");
}

void DratWriter::flush() {
  if (!out_.is_open()) return;
  if (!buffer_.empty()) {
    out_.write(buffer_.data(), static_cast<std::streamsize>(buffer_.size()));
    buffer_.clear();
  }
  out_.flush();
}

ProofCheck check_proof(const Formula& formula, const std::string& proof_path) {
  const auto started = std::chrono::steady_clock::now();
  ProofCheck result;

  Checker checker(formula.num_vars);
  for (const std::vector<Lit>& clause : formula.clauses) {
    std::vector<Lit> normalized = clause;
    if (!canonicalize_clause(normalized)) continue;
    for (Lit literal : normalized) {
      const Var var = lit_var(literal);
      if (var < 0 || var >= formula.num_vars) {
        result.error = "formula contains a literal outside the variable range";
        result.seconds = std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - started)
                             .count();
        return result;
      }
    }
    checker.add_original(normalized, result.error);
  }

  std::ifstream input(proof_path);
  if (!input) {
    result.error = "cannot open proof file: " + proof_path;
    result.seconds = std::chrono::duration<double>(
                         std::chrono::steady_clock::now() - started)
                         .count();
    return result;
  }

  std::string line;
  std::uint64_t line_number = 0;
  while (std::getline(input, line)) {
    ++line_number;
    const std::string text = trim(line);
    if (text.empty() || text.front() == 'c') continue;

    std::size_t position = 0;
    bool deletion = false;
    if (text[position] == 'd' &&
        (position + 1 == text.size() ||
         std::isspace(static_cast<unsigned char>(text[position + 1])))) {
      deletion = true;
      ++position;
    }

    std::istringstream tokens(text.substr(position));
    std::vector<Lit> clause;
    long long value = 0;
    bool terminated = false;
    bool bad_token = false;
    while (tokens >> value) {
      if (value == 0) {
        terminated = true;
        break;
      }
      if (value > formula.num_vars ||
          value < -static_cast<long long>(formula.num_vars)) {
        result.error = "proof line " + std::to_string(line_number) +
                       " has a literal outside the variable range";
        result.seconds = std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - started)
                             .count();
        return result;
      }
      clause.push_back(dimacs_to_lit(static_cast<int>(value)));
    }
    if (!terminated) {
      bad_token = true;
    }
    std::string extra;
    if (!bad_token && (tokens >> extra)) {
      bad_token = true;
    }
    if (bad_token) {
      result.error = "proof line " + std::to_string(line_number) +
                     " is not a terminated list of literals";
      result.seconds = std::chrono::duration<double>(
                           std::chrono::steady_clock::now() - started)
                           .count();
      return result;
    }

    if (!canonicalize_clause(clause)) {
      if (deletion) {
        result.error = "proof line " + std::to_string(line_number) +
                       " deletes a tautology";
        result.seconds = std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - started)
                             .count();
        return result;
      }
      continue;
    }

    std::string error;
    if (deletion) {
      if (!checker.remove_proof(clause, error)) {
        result.error = "proof line " + std::to_string(line_number) + ": " +
                       error;
        result.seconds = std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - started)
                             .count();
        return result;
      }
      ++result.deletions;
    } else {
      if (!checker.add_proof(clause, error)) {
        result.error = "proof line " + std::to_string(line_number) + ": " +
                       error;
        result.seconds = std::chrono::duration<double>(
                             std::chrono::steady_clock::now() - started)
                             .count();
        return result;
      }
      ++result.additions;
    }
  }

  result.rup_checks = checker.rup_checks();
  if (!checker.empty_present()) {
    result.error = "the proof does not derive the empty clause";
    result.seconds = std::chrono::duration<double>(
                         std::chrono::steady_clock::now() - started)
                         .count();
    return result;
  }

  result.ok = true;
  result.seconds = std::chrono::duration<double>(
                       std::chrono::steady_clock::now() - started)
                       .count();
  return result;
}

}  // namespace flint
