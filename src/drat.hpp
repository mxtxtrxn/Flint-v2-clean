#pragma once

#include <cstdint>
#include <fstream>
#include <string>
#include <vector>

#include "formula.hpp"
#include "lit.hpp"

namespace flint {

/// Writes a proof in the DRAT line format. The solver only produces steps that
/// are checkable by reverse unit propagation (RUP), so the companion checker
/// does not need the RAT rule.
class DratWriter {
 public:
  DratWriter() = default;
  ~DratWriter();

  DratWriter(const DratWriter&) = delete;
  DratWriter& operator=(const DratWriter&) = delete;

  bool open(const std::string& path);
  bool is_open() const { return out_.is_open(); }

  void add(const std::vector<Lit>& clause);
  void remove(const std::vector<Lit>& clause);
  void add_empty();
  void flush();

 private:
  void write_line(bool deletion, const std::vector<Lit>& clause);
  void write_raw(const std::string& text);

  std::ofstream out_;
  std::string buffer_;
};

struct ProofCheck {
  bool ok = false;
  std::string error;
  std::uint64_t additions = 0;
  std::uint64_t deletions = 0;
  std::uint64_t rup_checks = 0;
  double seconds = 0.0;
};

/// Checks a DRAT proof against a formula. Every addition must be RUP with
/// respect to the clauses accumulated so far, and the proof must finish with
/// the empty clause.
ProofCheck check_proof(const Formula& formula, const std::string& proof_path);

}  // namespace flint
