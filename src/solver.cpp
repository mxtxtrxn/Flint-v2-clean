#include "solver.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <mutex>
#include <thread>

#include "drat.hpp"

namespace flint {

class Solver::VarHeap {
 public:
  explicit VarHeap(const std::vector<double>& activity) : activity_(&activity) {}

  bool empty() const { return heap_.empty(); }
  bool contains(Var var) const { return pos_[var] >= 0; }

  void resize(int count) { pos_.assign(static_cast<std::size_t>(count), -1); }

  void insert(Var var) {
    if (pos_[var] >= 0) return;
    pos_[var] = static_cast<int>(heap_.size());
    heap_.push_back(var);
    sift_up(pos_[var]);
  }

  void remove(Var var) {
    const int index = pos_[var];
    if (index < 0) return;
    pos_[var] = -1;
    const Var last = heap_.back();
    heap_.pop_back();
    if (index < static_cast<int>(heap_.size())) {
      heap_[index] = last;
      pos_[last] = index;
      sift_down(index);
      sift_up(index);
    }
  }

  Var pop_max() {
    const Var var = heap_.front();
    remove(var);
    return var;
  }

  void increased(Var var) {
    if (pos_[var] >= 0) sift_up(pos_[var]);
  }

 private:
  bool less(Var a, Var b) const { return (*activity_)[a] < (*activity_)[b]; }

  void sift_up(int index) {
    const Var var = heap_[index];
    while (index > 0) {
      const int parent = (index - 1) / 2;
      if (!less(heap_[parent], var)) break;
      heap_[index] = heap_[parent];
      pos_[heap_[index]] = index;
      index = parent;
    }
    heap_[index] = var;
    pos_[var] = index;
  }

  void sift_down(int index) {
    const int count = static_cast<int>(heap_.size());
    const Var var = heap_[index];
    for (;;) {
      const int left = 2 * index + 1;
      if (left >= count) break;
      const int right = left + 1;
      const int best =
          (right < count && less(heap_[left], heap_[right])) ? right : left;
      if (!less(var, heap_[best])) break;
      heap_[index] = heap_[best];
      pos_[heap_[index]] = index;
      index = best;
    }
    heap_[index] = var;
    pos_[var] = index;
  }

  std::vector<Var> heap_;
  std::vector<int> pos_;
  const std::vector<double>* activity_;
};

Solver::Solver(int num_vars, const SolverConfig& config)
    : num_vars_(num_vars < 0 ? 0 : num_vars), config_(config) {
  assigns_.assign(static_cast<std::size_t>(num_vars_), -1);
  level_.assign(static_cast<std::size_t>(num_vars_), 0);
  reason_.assign(static_cast<std::size_t>(num_vars_), kCRefUndef);
  polarity_.assign(static_cast<std::size_t>(num_vars_),
                   config_.initial_phase ? 1 : 0);
  seen_.assign(static_cast<std::size_t>(num_vars_), 0);
  activity_.assign(static_cast<std::size_t>(num_vars_), 0.0);
  watches_.assign(static_cast<std::size_t>(num_vars_) * 2, {});
  level_stamps_.assign(static_cast<std::size_t>(num_vars_), 0);
  model_.assign(static_cast<std::size_t>(num_vars_), 0);

  order_ = new VarHeap(activity_);
  order_->resize(num_vars_);
  for (Var var = 0; var < num_vars_; ++var) order_->insert(var);

  rng_state_ = config_.seed == 0 ? 0x9E3779B97F4A7C15ull : config_.seed;
  max_learnts_ = static_cast<double>(std::max(1, config_.reduce_first));
}

Solver::~Solver() { delete order_; }

void Solver::add_clause(std::vector<Lit> clause) {
  if (decision_level() > 0) cancel_until(0);
  if (!canonicalize_clause(clause)) return;
  for (Lit lit : clause) {
    const Var var = lit_var(lit);
    if (var < 0 || var >= num_vars_) {
      ok_ = false;
      return;
    }
  }

  ++original_clauses_;
  if (clause.empty()) {
    ok_ = false;
    return;
  }
  if (clause.size() == 1) {
    units_.push_back(clause.front());
  } else {
    alloc_clause(clause, false, 0);
  }
  dirty_ = true;
}

int Solver::value_lit(Lit lit) const {
  const std::int8_t assigned = assigns_[static_cast<std::size_t>(lit_var(lit))];
  if (assigned < 0) return -1;
  return lit_sign(lit) ? (assigned ? 0 : 1) : (assigned ? 1 : 0);
}

bool Solver::enqueue(Lit lit, CRef reason) {
  const int value = value_lit(lit);
  if (value >= 0) return value == 1;
  const Var var = lit_var(lit);
  assigns_[static_cast<std::size_t>(var)] = lit_sign(lit) ? 0 : 1;
  level_[static_cast<std::size_t>(var)] = decision_level();
  reason_[static_cast<std::size_t>(var)] = reason;
  trail_.push_back(lit);
  order_->remove(var);
  return true;
}

void Solver::cancel_until(int level) {
  if (decision_level() <= level) return;
  const std::size_t limit = trail_limits_[static_cast<std::size_t>(level)];
  for (std::size_t index = trail_.size(); index > limit; --index) {
    const Lit lit = trail_[index - 1];
    const Var var = lit_var(lit);
    assigns_[static_cast<std::size_t>(var)] = -1;
    reason_[static_cast<std::size_t>(var)] = kCRefUndef;
    polarity_[static_cast<std::size_t>(var)] = lit_sign(lit) ? 0 : 1;
    level_[static_cast<std::size_t>(var)] = 0;
    order_->insert(var);
  }
  trail_.resize(limit);
  trail_limits_.resize(static_cast<std::size_t>(level));
  propagation_head_ = trail_.size();
}

void Solver::reset_root() {
  for (Var var = 0; var < num_vars_; ++var) {
    assigns_[static_cast<std::size_t>(var)] = -1;
    level_[static_cast<std::size_t>(var)] = 0;
    reason_[static_cast<std::size_t>(var)] = kCRefUndef;
    order_->insert(var);
  }
  trail_.clear();
  trail_limits_.clear();
  propagation_head_ = 0;
  dirty_ = false;

  for (Lit unit : units_) {
    if (!enqueue(unit, kCRefUndef)) {
      ok_ = false;
      break;
    }
  }
}

CRef Solver::propagate() {
  while (propagation_head_ < trail_.size()) {
    const Lit assigned = trail_[propagation_head_++];
    ++stats_.propagations;
    const Lit false_lit = lit_neg(assigned);
    std::vector<CRef>& watch = watches_[static_cast<std::size_t>(false_lit)];
    std::size_t read = 0;
    std::size_t write = 0;
    const std::size_t count = watch.size();
    CRef conflict = kCRefUndef;

    while (read < count) {
      const CRef ref = watch[read++];
      Clause& clause = clauses_[ref];
      if (clause.deleted) continue;

      Lit* lits = literals(ref);
      if (lits[0] == false_lit) {
        lits[0] = lits[1];
        lits[1] = false_lit;
      }
      const Lit first = lits[0];
      if (value_lit(first) == 1) {
        watch[write++] = ref;
        continue;
      }

      bool moved = false;
      for (std::uint32_t index = 2; index < clause.size; ++index) {
        if (value_lit(lits[index]) != 0) {
          lits[1] = lits[index];
          lits[index] = false_lit;
          watches_[static_cast<std::size_t>(lits[1])].push_back(ref);
          moved = true;
          break;
        }
      }
      if (moved) continue;

      watch[write++] = ref;
      const int first_value = value_lit(first);
      if (first_value == 0) {
        conflict = ref;
        while (read < count) {
          const CRef rest = watch[read++];
          if (!clauses_[rest].deleted) watch[write++] = rest;
        }
      } else if (first_value < 0) {
        enqueue(first, ref);
      }
    }

    watch.resize(write);
    if (conflict != kCRefUndef) {
      propagation_head_ = trail_.size();
      return conflict;
    }
  }
  propagation_head_ = trail_.size();
  return kCRefUndef;
}

CRef Solver::alloc_clause(const std::vector<Lit>& lits, bool learnt,
                          std::uint32_t lbd) {
  Clause clause;
  clause.offset = static_cast<std::uint64_t>(arena_.size());
  clause.size = static_cast<std::uint32_t>(lits.size());
  clause.activity = 0.0f;
  clause.lbd = lbd;
  clause.learnt = learnt;
  clause.deleted = false;
  arena_.insert(arena_.end(), lits.begin(), lits.end());
  clauses_.push_back(clause);

  const CRef ref = static_cast<CRef>(clauses_.size() - 1);
  if (lits.size() >= 2) {
    watches_[static_cast<std::size_t>(lits[0])].push_back(ref);
    watches_[static_cast<std::size_t>(lits[1])].push_back(ref);
  }
  if (learnt) ++learnt_count_;
  return ref;
}

bool Solver::locked(CRef ref) const {
  const Lit first = literal(ref, 0);
  return value_lit(first) == 1 &&
         reason_[static_cast<std::size_t>(lit_var(first))] == ref;
}

void Solver::analyze(CRef conflict, std::vector<Lit>& out,
                     int& backtrack_level, std::uint32_t& lbd) {
  out.clear();
  out.push_back(lit_undef);

  int path_count = 0;
  Lit propagated = lit_undef;
  int trail_index = static_cast<int>(trail_.size()) - 1;
  analyze_toclear_.clear();

  do {
    Clause& clause = clauses_[conflict];
    if (clause.learnt) bump_clause(conflict);

    const std::uint32_t start = propagated == lit_undef ? 0 : 1;
    for (std::uint32_t index = start; index < clause.size; ++index) {
      const Lit literal = arena_[clause.offset + index];
      const Var var = lit_var(literal);
      if (!seen_[static_cast<std::size_t>(var)] &&
          level_[static_cast<std::size_t>(var)] > 0) {
        bump_var(var);
        seen_[static_cast<std::size_t>(var)] = 1;
        if (level_[static_cast<std::size_t>(var)] >= decision_level()) {
          ++path_count;
        } else {
          out.push_back(literal);
        }
      }
    }

    while (!seen_[static_cast<std::size_t>(
        lit_var(trail_[static_cast<std::size_t>(trail_index)]))]) {
      --trail_index;
    }
    propagated = trail_[static_cast<std::size_t>(trail_index)];
    conflict = reason_[static_cast<std::size_t>(lit_var(propagated))];
    seen_[static_cast<std::size_t>(lit_var(propagated))] = 0;
    --path_count;
    --trail_index;
  } while (path_count > 0);

  out[0] = lit_neg(propagated);

  analyze_toclear_ = out;
  if (out.size() > 1) {
    std::uint64_t abstract_levels = 0;
    for (std::size_t index = 1; index < out.size(); ++index) {
      abstract_levels |= abstract_level(lit_var(out[index]));
    }
    std::size_t write = 1;
    for (std::size_t index = 1; index < out.size(); ++index) {
      const Var var = lit_var(out[index]);
      if (reason_[static_cast<std::size_t>(var)] == kCRefUndef ||
          !lit_redundant(out[index], abstract_levels)) {
        out[write++] = out[index];
      }
    }
    out.resize(write);
  }

  if (out.size() == 1) {
    backtrack_level = 0;
  } else {
    std::size_t highest = 1;
    for (std::size_t index = 2; index < out.size(); ++index) {
      if (level_[static_cast<std::size_t>(lit_var(out[index]))] >
          level_[static_cast<std::size_t>(lit_var(out[highest]))]) {
        highest = index;
      }
    }
    const Lit second = out[highest];
    out[highest] = out[1];
    out[1] = second;
    backtrack_level =
        level_[static_cast<std::size_t>(lit_var(second))];
  }

  lbd = 0;
  ++level_stamp_;
  for (Lit literal : out) {
    const std::size_t var = static_cast<std::size_t>(lit_var(literal));
    if (level_stamps_[var] != level_stamp_) {
      level_stamps_[var] = level_stamp_;
      ++lbd;
    }
  }

  for (Lit literal : analyze_toclear_) {
    seen_[static_cast<std::size_t>(lit_var(literal))] = 0;
  }
}

bool Solver::lit_redundant(Lit lit, std::uint64_t abstract_levels) {
  analyze_stack_.clear();
  analyze_stack_.push_back(lit);
  const std::size_t top = analyze_toclear_.size();

  while (!analyze_stack_.empty()) {
    const Lit current = analyze_stack_.back();
    analyze_stack_.pop_back();
    const CRef ref =
        reason_[static_cast<std::size_t>(lit_var(current))];
    const Clause& clause = clauses_[ref];

    for (std::uint32_t index = 1; index < clause.size; ++index) {
      const Lit other = arena_[clause.offset + index];
      const Var var = lit_var(other);
      if (seen_[static_cast<std::size_t>(var)] ||
          level_[static_cast<std::size_t>(var)] == 0) {
        continue;
      }
      if (reason_[static_cast<std::size_t>(var)] != kCRefUndef &&
          (abstract_level(var) & abstract_levels) != 0) {
        seen_[static_cast<std::size_t>(var)] = 1;
        analyze_stack_.push_back(other);
        analyze_toclear_.push_back(other);
      } else {
        for (std::size_t index2 = top; index2 < analyze_toclear_.size();
             ++index2) {
          seen_[static_cast<std::size_t>(
              lit_var(analyze_toclear_[index2]))] = 0;
        }
        analyze_toclear_.resize(top);
        return false;
      }
    }
  }
  return true;
}

std::vector<Lit> Solver::analyze_final(Lit assumption) {
  std::vector<Lit> conflict_literals;
  const Lit implied = lit_neg(assumption);
  seen_[static_cast<std::size_t>(lit_var(implied))] = 1;
  conflict_literals.push_back(implied);

  for (std::size_t index = trail_.size(); index > 0; --index) {
    const Lit literal = trail_[index - 1];
    const Var var = lit_var(literal);
    if (!seen_[static_cast<std::size_t>(var)]) continue;
    const CRef reason = reason_[static_cast<std::size_t>(var)];
    if (reason == kCRefUndef) {
      conflict_literals.push_back(lit_neg(literal));
    } else {
      const Clause& clause = clauses_[reason];
      for (std::uint32_t other = 1; other < clause.size; ++other) {
        const Var other_var = lit_var(arena_[clause.offset + other]);
        if (level_[static_cast<std::size_t>(other_var)] > 0) {
          seen_[static_cast<std::size_t>(other_var)] = 1;
        }
      }
    }
    seen_[static_cast<std::size_t>(var)] = 0;
  }
  seen_[static_cast<std::size_t>(lit_var(implied))] = 0;

  std::vector<Lit> core;
  for (Lit literal : conflict_literals) {
    const Lit candidate = lit_neg(literal);
    if (std::find(assumptions_.begin(), assumptions_.end(), candidate) ==
        assumptions_.end()) {
      continue;
    }
    if (std::find(core.begin(), core.end(), candidate) == core.end()) {
      core.push_back(candidate);
    }
  }
  return core;
}

void Solver::bump_var(Var var) {
  activity_[static_cast<std::size_t>(var)] += var_increment_;
  if (activity_[static_cast<std::size_t>(var)] > 1e100) {
    rescale_activities();
  }
  order_->increased(var);
}

void Solver::bump_clause(CRef ref) {
  Clause& clause = clauses_[ref];
  clause.activity += static_cast<float>(clause_increment_);
  if (clause.activity > 1e20f) {
    for (Clause& other : clauses_) other.activity *= 1e-20f;
    clause_increment_ *= 1e-20;
  }
}

void Solver::rescale_activities() {
  for (double& value : activity_) value *= 1e-100;
  var_increment_ *= 1e-100;
}

Lit Solver::pick_branch() {
  if (config_.random_var_freq > 0.0 && num_vars_ > 0) {
    if (random_double() < config_.random_var_freq) {
      for (int attempt = 0; attempt < 64; ++attempt) {
        const Var var =
            static_cast<Var>(random_u64() % static_cast<std::uint64_t>(num_vars_));
        if (assigns_[static_cast<std::size_t>(var)] < 0) {
          return mk_lit(var, polarity_[static_cast<std::size_t>(var)] == 0);
        }
      }
    }
  }

  while (!order_->empty()) {
    const Var var = order_->pop_max();
    if (assigns_[static_cast<std::size_t>(var)] < 0) {
      return mk_lit(var, polarity_[static_cast<std::size_t>(var)] == 0);
    }
  }
  return lit_undef;
}

void Solver::reduce_db() {
  ++stats_.reductions;
  std::vector<CRef> candidates;
  candidates.reserve(learnt_count_);

  for (CRef ref = 0; ref < clauses_.size(); ++ref) {
    const Clause& clause = clauses_[ref];
    if (!clause.learnt || clause.deleted) continue;
    if (clause.size <= 2) continue;
    if (clause.lbd <= 2) continue;
    if (locked(ref)) continue;
    candidates.push_back(ref);
  }

  std::sort(candidates.begin(), candidates.end(), [this](CRef left, CRef right) {
    const Clause& a = clauses_[left];
    const Clause& b = clauses_[right];
    if (a.lbd != b.lbd) return a.lbd > b.lbd;
    return a.activity < b.activity;
  });

  std::size_t target = 0;
  if (learnt_count_ > static_cast<std::size_t>(max_learnts_)) {
    target = learnt_count_ - static_cast<std::size_t>(max_learnts_);
  }
  target = std::max(target, candidates.size() / 2);

  for (std::size_t index = 0;
       index < candidates.size() && index < target; ++index) {
    Clause& clause = clauses_[candidates[index]];
    if (proof_ != nullptr) {
      const Lit* begin = arena_.data() + clause.offset;
      proof_->remove(std::vector<Lit>(begin, begin + clause.size));
    }
    clause.deleted = true;
    --learnt_count_;
    ++deleted_count_;
    ++stats_.removed;
  }

  max_learnts_ += config_.reduce_inc;
  if (decision_level() == 0) garbage_collect();
}

void Solver::garbage_collect() {
  if (deleted_count_ == 0) return;

  std::vector<Clause> compacted;
  std::vector<Lit> compacted_arena;
  compacted.reserve(clauses_.size() - deleted_count_);
  std::vector<CRef> remap(clauses_.size(), kCRefUndef);

  for (CRef ref = 0; ref < clauses_.size(); ++ref) {
    const Clause& clause = clauses_[ref];
    if (clause.deleted) continue;
    const CRef next = static_cast<CRef>(compacted.size());
    remap[ref] = next;
    Clause copy = clause;
    copy.offset = static_cast<std::uint64_t>(compacted_arena.size());
    compacted_arena.insert(compacted_arena.end(),
                           arena_.begin() + static_cast<std::ptrdiff_t>(clause.offset),
                           arena_.begin() +
                               static_cast<std::ptrdiff_t>(clause.offset + clause.size));
    compacted.push_back(copy);
  }

  for (Var var = 0; var < num_vars_; ++var) {
    const CRef reason = reason_[static_cast<std::size_t>(var)];
    if (reason != kCRefUndef) {
      reason_[static_cast<std::size_t>(var)] = remap[reason];
    }
  }

  for (std::vector<CRef>& watch : watches_) watch.clear();
  clauses_ = std::move(compacted);
  arena_ = std::move(compacted_arena);

  for (CRef ref = 0; ref < clauses_.size(); ++ref) {
    const Clause& clause = clauses_[ref];
    if (clause.size >= 2) {
      watches_[static_cast<std::size_t>(arena_[clause.offset])].push_back(ref);
      watches_[static_cast<std::size_t>(arena_[clause.offset + 1])].push_back(ref);
    }
  }

  deleted_count_ = 0;
  ++stats_.gc_runs;
}

namespace {

double luby_value(double base, int index) {
  int size = 1;
  int sequence = 0;
  while (size < index + 1) {
    size = 2 * size + 1;
    ++sequence;
  }
  while (size - 1 != index) {
    size = (size - 1) >> 1;
    --sequence;
    index = index % size;
  }
  return std::pow(base, sequence);
}

SolverConfig diversified_config(int worker, std::uint64_t seed,
                                std::atomic<bool>* stop, double timeout) {
  SolverConfig config;
  config.seed = seed + static_cast<std::uint64_t>(worker) * 7919ull;
  config.stop = stop;
  config.time_limit_seconds = timeout;
  switch (worker % 4) {
    case 0:
      config.var_decay = 0.95;
      config.restart_first = 100;
      break;
    case 1:
      config.var_decay = 0.90;
      config.restart_first = 50;
      config.random_var_freq = 0.02;
      break;
    case 2:
      config.var_decay = 0.98;
      config.restart_first = 200;
      config.luby_restarts = false;
      break;
    default:
      config.var_decay = 0.93;
      config.restart_first = 75;
      config.random_var_freq = 0.05;
      config.initial_phase = false;
      break;
  }
  return config;
}

}  // namespace

Status Solver::search() {
  std::uint64_t conflicts_since_restart = 0;
  std::uint64_t iterations = 0;
  restart_count_ = 0;

  for (;;) {
    if ((++iterations & 0xFFu) == 0 && should_abort()) {
      cancel_until(0);
      return Status::Unknown;
    }

    const CRef conflict = propagate();
    if (conflict != kCRefUndef) {
      ++stats_.conflicts;
      ++conflicts_since_restart;

      if (decision_level() == 0) {
        ok_ = false;
        if (proof_ != nullptr) proof_->add_empty();
        return Status::Unsat;
      }

      std::vector<Lit> learnt;
      int backtrack_level = 0;
      std::uint32_t lbd = 0;
      analyze(conflict, learnt, backtrack_level, lbd);

      cancel_until(backtrack_level);
      if (learnt.empty()) {
        ok_ = false;
        return Status::Unsat;
      }

      const bool lost_assumptions = backtrack_level < base_level_;
      if (learnt.size() == 1) {
        units_.push_back(learnt.front());
        ++stats_.learnt;
        if (proof_ != nullptr) proof_->add(learnt);
        if (value_lit(learnt.front()) < 0) {
          enqueue(learnt.front(), kCRefUndef);
        }
      } else {
        const CRef reason = alloc_clause(learnt, true, lbd);
        ++stats_.learnt;
        if (proof_ != nullptr) proof_->add(learnt);
        if (value_lit(learnt.front()) < 0) {
          enqueue(learnt.front(), reason);
        }
      }

      if (lost_assumptions && !reapply_assumptions()) {
        return Status::Unsat;
      }

      var_increment_ *= 1.0 / config_.var_decay;
      if (var_increment_ > 1e100) rescale_activities();
      clause_increment_ *= 1.0 / config_.clause_decay;

      const double limit =
          config_.luby_restarts
              ? static_cast<double>(config_.restart_first) *
                    luby_value(2.0, static_cast<int>(restart_count_))
              : static_cast<double>(config_.restart_first) *
                    std::pow(1.5, static_cast<double>(restart_count_));
      if (static_cast<double>(conflicts_since_restart) >= limit) {
        cancel_until(base_level_);
        conflicts_since_restart = 0;
        ++restart_count_;
        ++stats_.restarts;
        if (learnt_count_ > static_cast<std::size_t>(max_learnts_)) {
          reduce_db();
        }
      }
    } else {
      const Lit next = pick_branch();
      if (next == lit_undef) {
        model_.assign(static_cast<std::size_t>(num_vars_), 0);
        for (Var var = 0; var < num_vars_; ++var) {
          model_[static_cast<std::size_t>(var)] =
              assigns_[static_cast<std::size_t>(var)] > 0 ? 1 : 0;
        }
        cancel_until(0);
        return Status::Sat;
      }
      new_decision_level();
      enqueue(next, kCRefUndef);
      ++stats_.decisions;
    }
  }
}

bool Solver::reapply_assumptions() {
  for (Lit assumption : assumptions_) {
    const int value = value_lit(assumption);
    if (value == 1) continue;
    if (value == 0) {
      core_ = analyze_final(assumption);
      return false;
    }
    new_decision_level();
    if (!enqueue(assumption, kCRefUndef)) {
      core_ = assumptions_;
      return false;
    }
    if (propagate() != kCRefUndef) {
      core_ = assumptions_;
      return false;
    }
  }
  base_level_ = decision_level();
  return true;
}

bool Solver::should_abort() {
  if (config_.stop != nullptr &&
      config_.stop->load(std::memory_order_relaxed)) {
    return true;
  }
  if (config_.time_limit_seconds > 0.0) {
    const double now = std::chrono::duration<double>(
                           std::chrono::steady_clock::now().time_since_epoch())
                           .count();
    if (now >= deadline_) return true;
  }
  return false;
}

std::uint64_t Solver::random_u64() {
  rng_state_ += 0x9E3779B97F4A7C15ull;
  std::uint64_t value = rng_state_;
  value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
  value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
  return value ^ (value >> 31);
}

double Solver::random_double() {
  return static_cast<double>(random_u64() >> 11) *
         (1.0 / 9007199254740992.0);
}

Status Solver::solve(const std::vector<Lit>& assumptions) {
  const auto started = std::chrono::steady_clock::now();
  stats_ = SolveStats();
  core_.clear();
  assumptions_.clear();
  for (Lit assumption : assumptions) {
    const Var var = lit_var(assumption);
    if (var < 0 || var >= num_vars_) return Status::Unknown;
    assumptions_.push_back(assumption);
  }

  if (!ok_) {
    if (proof_ != nullptr) proof_->add_empty();
    stats_.seconds = std::chrono::duration<double>(
                         std::chrono::steady_clock::now() - started)
                         .count();
    return Status::Unsat;
  }

  if (config_.time_limit_seconds > 0.0) {
    deadline_ = std::chrono::duration<double>(
                    std::chrono::steady_clock::now().time_since_epoch())
                    .count() +
                config_.time_limit_seconds;
  }

  if (dirty_) reset_root();
  if (!ok_) {
    if (proof_ != nullptr) proof_->add_empty();
    stats_.seconds = std::chrono::duration<double>(
                         std::chrono::steady_clock::now() - started)
                         .count();
    return Status::Unsat;
  }

  if (propagate() != kCRefUndef) {
    ok_ = false;
    if (proof_ != nullptr) proof_->add_empty();
    cancel_until(0);
    stats_.seconds = std::chrono::duration<double>(
                         std::chrono::steady_clock::now() - started)
                         .count();
    return Status::Unsat;
  }

  base_level_ = 0;
  if (!assumptions_.empty() && !reapply_assumptions()) {
    cancel_until(0);
    stats_.seconds = std::chrono::duration<double>(
                         std::chrono::steady_clock::now() - started)
                         .count();
    return Status::Unsat;
  }

  const Status status = search();
  cancel_until(0);
  if (proof_ != nullptr) proof_->flush();
  stats_.seconds = std::chrono::duration<double>(
                       std::chrono::steady_clock::now() - started)
                       .count();
  return status;
}

PortfolioResult solve_portfolio(const Formula& formula,
                                const PortfolioOptions& options) {
  PortfolioResult result;
  const auto started = std::chrono::steady_clock::now();
  int threads = std::max(1, options.threads);
  if (options.deterministic) threads = 1;
  result.threads_used = threads;

  if (threads == 1) {
    SolverConfig config;
    config.seed = options.seed;
    config.time_limit_seconds = options.timeout_seconds;
    Solver solver(formula.num_vars, config);
    for (const std::vector<Lit>& clause : formula.clauses) {
      solver.add_clause(clause);
    }
    result.status = solver.solve();
    result.model = solver.model();
    result.stats = solver.stats();
    result.winner = 0;
    result.seconds = std::chrono::duration<double>(
                         std::chrono::steady_clock::now() - started)
                         .count();
    return result;
  }

  std::atomic<bool> stop{false};
  std::mutex mutex;
  std::vector<SolveStats> stats(static_cast<std::size_t>(threads));
  std::vector<std::vector<std::int8_t>> models(
      static_cast<std::size_t>(threads));
  int winner = -1;
  Status final_status = Status::Unknown;
  std::vector<std::thread> workers;
  workers.reserve(static_cast<std::size_t>(threads));

  for (int worker = 0; worker < threads; ++worker) {
    workers.emplace_back([&, worker]() {
      SolverConfig config = diversified_config(worker, options.seed, &stop,
                                               options.timeout_seconds);
      Solver solver(formula.num_vars, config);
      for (const std::vector<Lit>& clause : formula.clauses) {
        solver.add_clause(clause);
      }
      const Status status = solver.solve();
      stats[static_cast<std::size_t>(worker)] = solver.stats();
      std::vector<std::int8_t> model = solver.model();
      std::lock_guard<std::mutex> lock(mutex);
      if (winner < 0 && (status == Status::Sat || status == Status::Unsat)) {
        winner = worker;
        final_status = status;
        result.model = std::move(model);
        stop.store(true, std::memory_order_relaxed);
      }
    });
  }

  for (std::thread& worker : workers) worker.join();

  result.winner = winner;
  result.status = winner < 0 ? Status::Unknown : final_status;
  if (winner >= 0) {
    result.stats = stats[static_cast<std::size_t>(winner)];
  }
  result.seconds = std::chrono::duration<double>(
                       std::chrono::steady_clock::now() - started)
                       .count();
  return result;
}

}  // namespace flint


