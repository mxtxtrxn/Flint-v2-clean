#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

#include "formula.hpp"
#include "lit.hpp"

namespace flint {

class DratWriter;

using CRef = std::uint32_t;
constexpr CRef kCRefUndef = 0xFFFFFFFFu;

/// A clause stored in the solver arena. The first two literals are the watched
/// ones for clauses with two or more literals.
struct Clause {
  std::uint64_t offset = 0;
  std::uint32_t size = 0;
  float activity = 0.0f;
  std::uint32_t lbd = 0;
  bool learnt = false;
  bool deleted = false;
};

enum class Status { Unknown, Sat, Unsat };

struct SolveStats {
  std::uint64_t decisions = 0;
  std::uint64_t propagations = 0;
  std::uint64_t conflicts = 0;
  std::uint64_t restarts = 0;
  std::uint64_t learnt = 0;
  std::uint64_t removed = 0;
  std::uint64_t reductions = 0;
  std::uint64_t gc_runs = 0;
  double seconds = 0.0;
};

struct SolverConfig {
  double var_decay = 0.95;
  double clause_decay = 0.999;
  int restart_first = 100;
  bool luby_restarts = true;
  int reduce_first = 2000;
  int reduce_inc = 300;
  double random_var_freq = 0.0;
  bool initial_phase = true;
  std::uint64_t seed = 1;
  std::atomic<bool>* stop = nullptr;
  double time_limit_seconds = 0.0;
};

/// A CDCL solver with two watched literals, first-UIP learning, recursive
/// clause minimization, VSIDS, phase saving, Luby restarts, learnt clause
/// reduction and an optional RUP proof log.
class Solver {
 public:
  explicit Solver(int num_vars, const SolverConfig& config = SolverConfig());
  ~Solver();

  Solver(const Solver&) = delete;
  Solver& operator=(const Solver&) = delete;

  /// Adds a clause. The clause is canonicalized: duplicates are removed and a
  /// tautology is dropped. It may be called between solve calls.
  void add_clause(std::vector<Lit> clause);

  void set_proof(DratWriter* writer) { proof_ = writer; }

  Status solve(const std::vector<Lit>& assumptions = std::vector<Lit>());

  const std::vector<std::int8_t>& model() const { return model_; }
  const std::vector<Lit>& unsat_core() const { return core_; }
  const SolveStats& stats() const { return stats_; }
  int num_vars() const { return num_vars_; }
  std::size_t original_clauses() const { return original_clauses_; }

 private:
  class VarHeap;

  Lit* literals(CRef ref) { return arena_.data() + clauses_[ref].offset; }
  const Lit* literals(CRef ref) const {
    return arena_.data() + clauses_[ref].offset;
  }
  Lit literal(CRef ref, std::uint32_t index) const {
    return arena_[clauses_[ref].offset + index];
  }

  int value_lit(Lit lit) const;
  int decision_level() const {
    return static_cast<int>(trail_limits_.size());
  }
  bool enqueue(Lit lit, CRef reason);
  void new_decision_level() { trail_limits_.push_back(trail_.size()); }
  void cancel_until(int level);
  void reset_root();
  CRef propagate();
  CRef alloc_clause(const std::vector<Lit>& lits, bool learnt,
                    std::uint32_t lbd);
  bool locked(CRef ref) const;
  void analyze(CRef conflict, std::vector<Lit>& out, int& backtrack_level,
               std::uint32_t& lbd);
  bool lit_redundant(Lit lit, std::uint64_t abstract_levels);
  std::vector<Lit> analyze_final(Lit assumption);
  void bump_var(Var var);
  void bump_clause(CRef ref);
  void rescale_activities();
  Lit pick_branch();
  void reduce_db();
  void garbage_collect();
  Status search();
  bool reapply_assumptions();
  bool should_abort();
  std::uint64_t random_u64();
  double random_double();
  std::uint64_t abstract_level(Var var) const {
    return 1ull << (static_cast<unsigned>(level_[var]) & 63u);
  }

  int num_vars_;
  SolverConfig config_;

  std::vector<std::int8_t> assigns_;
  std::vector<int> level_;
  std::vector<CRef> reason_;
  std::vector<std::uint8_t> polarity_;
  std::vector<std::uint8_t> seen_;
  std::vector<double> activity_;
  double var_increment_ = 1.0;
  double clause_increment_ = 1.0;

  std::vector<Clause> clauses_;
  std::vector<Lit> arena_;
  std::vector<std::vector<CRef>> watches_;
  std::vector<Lit> units_;

  std::vector<Lit> trail_;
  std::vector<std::size_t> trail_limits_;
  std::size_t propagation_head_ = 0;

  std::vector<Lit> learnt_clause_;
  std::vector<Lit> analyze_stack_;
  std::vector<Lit> analyze_toclear_;
  std::vector<std::uint64_t> level_stamps_;
  std::uint64_t level_stamp_ = 0;

  std::vector<Lit> assumptions_;
  std::vector<Lit> core_;
  int base_level_ = 0;

  std::size_t original_clauses_ = 0;
  std::size_t learnt_count_ = 0;
  double max_learnts_ = 0.0;
  std::size_t deleted_count_ = 0;

  bool ok_ = true;
  bool dirty_ = true;
  std::uint64_t rng_state_ = 0;
  std::uint64_t conflicts_until_restart_ = 0;
  std::uint64_t restart_count_ = 0;
  double deadline_ = 0.0;

  std::vector<std::int8_t> model_;
  SolveStats stats_;
  DratWriter* proof_ = nullptr;
  VarHeap* order_ = nullptr;
};

struct PortfolioOptions {
  int threads = 1;
  std::uint64_t seed = 1;
  double timeout_seconds = 0.0;
  bool deterministic = false;
};

struct PortfolioResult {
  Status status = Status::Unknown;
  std::vector<std::int8_t> model;
  SolveStats stats;
  int winner = -1;
  int threads_used = 1;
  double seconds = 0.0;
};

/// Runs one solver per thread with diversified parameters. The first worker to
/// finish decides the result; a solved SAT model or a proved UNSAT answer is
/// final. Threads are independent copies; clauses are not shared yet.
PortfolioResult solve_portfolio(const Formula& formula,
                                const PortfolioOptions& options);

}  // namespace flint
