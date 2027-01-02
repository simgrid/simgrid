/* Copyright (c) 2014-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/explo/BeFSExplorer.hpp"
#include "src/mc/api/RemoteApp.hpp"
#include "src/mc/api/states/SleepSetState.hpp"
#include "src/mc/api/states/WutState.hpp"
#include "src/mc/explo/ReductedExplorer.hpp"
#include "src/mc/explo/odpor/Execution.hpp"
#include "src/mc/explo/reduction/Reduction.hpp"
#include "src/mc/mc_config.hpp"
#include "src/mc/mc_record.hpp"
#include "src/mc/remote/CheckerSide.hpp"
#include "src/mc/transition/Transition.hpp"

#include "xbt/asserts.h"
#include "xbt/log.h"
#include "xbt/random.hpp"

#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <unistd.h>
#include <vector>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_befs, mc, "BeFS exploration algorithm of the model-checker");

namespace simgrid::mc {

RecordTrace BeFSExplorer::get_record_trace() // override
{
  RecordTrace res;

  if (stack_.empty())
    return res;

  if (const auto trans = stack_.back()->get_transition_out(); trans != nullptr)
    res.push_back(trans.get());
  for (const auto* state = stack_.back().get(); state != nullptr; state = state->get_parent_state()) {
    auto const& internal = state->get_internal_transitions();
    for (auto it = internal.rbegin(); it != internal.rend(); ++it)
      res.push_front(it->get());
    if (state->get_transition_in() != nullptr)
      res.push_front(state->get_transition_in().get());
  }

  return res;
}

void BeFSExplorer::restore_stack(StatePtr state)
{
  XBT_DEBUG("Going to restore stack. Current depth is %zu; chosen state is #%lu", stack_.size(), state->get_num());
  std::deque<State*> path;
  for (State* current_state = state.get(); current_state != nullptr; current_state = current_state->get_parent_state())
    path.push_front(current_state);
  // NOTE: The outgoing transition for the top-most state of the  stack refers to that which was taken
  // as part of the last trace explored by the algorithm. Thus, only the sequence of transitions leading up to,
  // but not including, the last state must be included when reconstructing the Exploration for SDPOR.
  // If we are exploring in a branch BeFS manner (and not a step manner), the races of the events that were already
  // explored were computed once. The states that a reduction inserted but that were not explored yet are not: the
  // uniform strategy may restore the stack down to such a state, and the races of their events remain to compute.
  // The internal states of a macro-state were all explored before their fusion.
  // A macro-state appears once per position, the first ones being its internal states.
  const bool branch_manner = _sg_mc_befs_threshold == 0;

  // The new stack and execution: position k of the stack is the state before event k, and event k belongs to the state
  // at position k + 1 (which tells whether its races are computed)
  std::vector<State*> states;
  std::vector<TransitionPtr> events;
  for (State* s : path) {
    if (s->get_transition_in() != nullptr)
      events.push_back(s->get_transition_in());
    for (auto const& transition : s->get_internal_transitions()) {
      states.push_back(s);
      events.push_back(transition);
    }
    states.push_back(s);
  }

  // Keep the prefix that the current stack and execution share with the new ones: pushing an event scans back the
  // events of each actor, so rebuilding the whole execution at each backtrack costs much more than rebuilding its end.
  // Only in branch manner, where the races of a kept event are computed iff those of its state are.
  size_t kept = 0;
  if (branch_manner)
    while (kept < states.size() && kept < stack_.size() && stack_[kept].get() == states[kept] &&
           (kept == 0 ||
            execution_seq_.get_transition_for_handle(static_cast<unsigned>(kept - 1)) == events[kept - 1].get()))
      kept++;
  stack_.resize(kept);
  if (kept == 0)
    execution_seq_ = odpor::Execution();
  while (execution_seq_.size() + 1 > std::max<size_t>(kept, 1))
    execution_seq_.remove_last_event();
  for (size_t e = 0; e + 1 < kept; e++) // Their races may have been computed since they were pushed
    if (states[e + 1]->are_incoming_races_computed())
      execution_seq_.get_event_with_handle(static_cast<odpor::Execution::EventHandle>(e)).consider_races();

  for (size_t k = kept; k < states.size(); k++) {
    if (k > 0 && k - 1 >= execution_seq_.size())
      execution_seq_.push_transition(events[k - 1], branch_manner and states[k]->are_incoming_races_computed());
    stack_.emplace_back(states[k]);
  }
  compact_from_ = stack_.size() - 1;
  XBT_DEBUG("Replaced stack by %s", get_record_trace().to_string().c_str());
}

stack_t BeFSExplorer::get_stack()
{
  // The critical transition search needs a full state at each position: split the macro-states of the stack
  bool split = false;
  for (auto const& state : stack_)
    while (not state->get_internal_transitions().empty()) {
      static_cast<WutState*>(state.get())->split_at(0);
      split = true;
    }
  if (split)
    restore_stack(stack_.back());
  return stack_;
}

void BeFSExplorer::log_state() // override
{
  on_log_state_signal(get_remote_app());
  XBT_INFO("BeFS exploration ended. %ld unique states visited; %lu explored traces (%lu transition replays, "
           "%lu states "
           "visited overall)",
           State::get_expanded_states(), explored_traces_, Transition::get_replayed_transitions(),
           static_cast<unsigned long>(visited_states_count_));
  Exploration::log_state();
}

void BeFSExplorer::run()
{
  XBT_INFO("Start a BeFS exploration. Reduction is: %s.", to_c_str(reduction_->get_kind()));
  on_exploration_start_signal(get_remote_app());

  auto initial_state = reduction_->state_create(get_remote_app());

  XBT_DEBUG("**************************************************");

  const auto start_time = std::chrono::steady_clock::now();

  stack_.push_back(initial_state);
  visited_states_count_++;

  /* Get an enabled actor and insert it in the interleave set of the initial state */
  XBT_DEBUG("Initial state. %lu actors to consider", stack_.back()->get_actor_count());

  opened_states_.emplace_back(stack_.back());

  /* This function runs the Best First Search algorithm the state space.
   * We do so iteratively instead of recursively, dealing with the call stack manually.
   * This allows one to explore the call stack at will. */

  while (not stack_.empty()) {
    /* Get current state */
    State* state = stack_.back().get();

    XBT_DEBUG("**************************************************");
    XBT_DEBUG("Exploration depth=%zu (state:#%lu; %zu interleaves todo; %zu currently opened states)", stack_.size(),
              state->get_num(), state->count_todo(), opened_states_.size());

    // Backtrack if we reached the maximum depth
    if (ssize_t max = _sg_mc_max_depth; max > 0 && stack_.size() > (std::size_t)max) {
      XBT_WARN("/!\\ Max depth of %d reached! THIS WILL PROBABLY BREAK the reduction /!\\", _sg_mc_max_depth.get());
      XBT_WARN("/!\\ Any bug you may find are real, but not finding bug doesn't mean anything /!\\");
      XBT_WARN("/!\\ You should consider changing the depth limit with --cfg=model-check/max-depth /!\\");
      XBT_WARN("/!\\ Asumming you know what you are doing, the trace ends here as if no actor could run /!\\");

      // As in DFS: nothing is explored below this state. Marking it to delete instead left its actors to explore, so
      // the backtrack chose it again, after the garbage collection had cut it from its parents.
      state->mark_as_leaf();
    }

    // Search for the next transition
    const Aid next = reduction_->next_to_explore(execution_seq_, &stack_);

    if (not next.has_value()) {

      // If there is no more transition in the current state (or if ODPOR picked an actor that is not enabled --
      // ReversibleRace is an overapproximation), backtrace
      XBT_VERB("%lu actors remain, but none of them need to be interleaved (depth %zu).", state->get_actor_count(),
               stack_.size() + 1);
      Exploration::check_deadlock(*state);

      if (state->get_actor_count() == 0) {
        // Compute the race when reaching a leaf, and apply them immediately
        Reduction::RaceUpdate* todo_updates = reduction_->races_computation(execution_seq_, &stack_, &opened_states_);
        reduction_->compact(stack_, compact_from_, todo_updates);
        reduction_->apply_race_update(get_remote_app(), todo_updates, &opened_states_);
        reduction_->delete_race_update(todo_updates);
        state->on_branch_completion();

        explored_traces_++;
        // Costly verification used to check against algorithm optimality
        if (_sg_mc_debug_optimality)
          odpor::MazurkiewiczTraces::record_new_execution(execution_seq_);
        get_remote_app().finalize_app();
        XBT_VERB("Execution came to an end at %s", get_record_trace().to_string().c_str());
        XBT_VERB("(state: %lu, depth: %zu, %lu explored traces)", state->get_num(), stack_.size(), explored_traces_);
        report_correct_execution(state);

        state->mark_to_delete(); // This state is fully explored, let's suppress it when we can
        if (_sg_mc_max_traces > 0 && explored_traces_ >= static_cast<unsigned long>(_sg_mc_max_traces.get())) {
          XBT_INFO("Stopping after %lu explored traces, as requested with model-check/max-traces.", explored_traces_);
          break;
        }
      }

      if (_sg_mc_eta_steps != 0 and explored_traces_ % abs(_sg_mc_eta_steps) == 0) {
        const double now      = std::chrono::duration<double>(std::chrono::steady_clock::now() - start_time).count();
        double states_per_sec = ((double)State::get_expanded_states()) / now;
        double ETA =
            (initial_state->get_expected_total_children() - static_cast<double>(State::get_expanded_states())) /
            states_per_sec / 60 / 60;
        XBT_INFO("[%lu traces in %.0fs] Explored a total of %.5e/%.5e states (%.0f states/second and %.0f "
                 "traces/second). Hence %3.2f%% completion rate. Completion in %.2f hours.",
                 explored_traces_, now, (double)State::get_expanded_states(),
                 initial_state->get_expected_total_children(), states_per_sec, ((double)explored_traces_) / now,
                 std::min(99.99, 100.0 * static_cast<double>(State::get_expanded_states()) /
                                     initial_state->get_expected_total_children()),
                 ETA);
      }

      this->backtrack();
      continue;
    }

    xbt_assert(state->is_actor_enabled(next));

    if (_sg_mc_befs_threshold != 0) {
      auto dist = Exploration::get_strategy()->get_actor_valuation_in(state, next);
      auto best = best_opened_state();
      if (best != nullptr) {
        int best_dist = best->next_transition_guided().second;
        opened_states_.emplace_back(std::move(best));
        if ((float)(dist * _sg_mc_befs_threshold) / 100.0 > (float)best_dist) {
          XBT_VERB("current selected dist:%d vs. best*rate:%d", dist, best_dist);
          opened_states_.emplace_back(std::move(state));
          this->backtrack();
          continue;
        }
      }
    }

    // If we use a state containing a sleep state, display it during debug
    if (XBT_LOG_ISENABLED(mc_befs, xbt_log_priority_verbose) && reduction_->get_kind() != ReductionMode::none) {
      auto sleep_state = static_cast<SleepSetState*>(state);
      if (not sleep_state->get_sleep_set().empty()) {
        XBT_VERB("Sleep set actually containing:");

        for (const auto& [aid, transition] : sleep_state->get_sleep_set())
          XBT_VERB("  <%d,%s>", aid.c_val(), transition->to_string().c_str());
      }
    }

    if (XBT_LOG_ISENABLED(mc_befs, xbt_log_priority_debug)) {
      auto todo = state->get_actor_at(next).get_transition();
      XBT_DEBUG("wanna execute %d: %.60s", next.c_val(), todo->to_string().c_str());
    }

    /* Actually answer the request: let's execute the selected request (MCed does one step) */
    auto executed_transition = state->execute_next(next, get_remote_app());
    on_transition_execute_signal(state->get_transition_out().get(), get_remote_app());

    XBT_VERB("Executed %d: %.60s (stack depth: %zu, state: %lu, %zu interleaves, %zu opened states)",
             state->get_transition_out()->aid_.c_val(), state->get_transition_out()->to_string().c_str(), stack_.size(),
             state->get_num(), state->count_todo(), opened_states_.size());

    /* Create the new expanded state (copy the state of MCed into our MCer data) */
    auto next_state = reduction_->state_create(get_remote_app(), state, executed_transition);

    if (_sg_mc_cached_states_interval > 0 && next_state->get_num() % _sg_mc_cached_states_interval == 0) {
      static auto max_files = static_cast<unsigned int>(sysconf(_SC_OPEN_MAX));

      // Save 100 FDs for when we want to restart an old fork: we need a new socket for it
      if (CheckerSide::get_count() > max_files - 100) {
        // For now, each CheckerSide takes 4 FDs, and we have about 12 FDs before creating the first CheckerSide
        auto cur_files = static_cast<int>(
            std::distance(std::filesystem::directory_iterator("/proc/self/fd"), std::filesystem::directory_iterator{}));
        XBT_CRITICAL("Skipping a cached state because the amount of open files is too high: %d open files out of %u. "
                     "Please increase the max with `ulimit -n <value>` to improve the performances.",
                     (int)cur_files, max_files);
      } else
        next_state->set_state_factory(get_remote_app().clone_checker_side());
    }
    on_state_creation_signal(next_state.get(), get_remote_app());

    visited_states_count_++;

    stack_.emplace_back(std::move(next_state));
    execution_seq_.push_transition(std::move(executed_transition));
    race_detector_.check(execution_seq_, get_remote_app().get_replayed_traces());

    if (dot_output_ != nullptr)
      dot_output("\"%lu\" -> \"%lu\" [%s];\n", state->get_num(), stack_.back()->get_num(),
                 state->get_transition_out()->dot_string().c_str());
  }
  log_state();
}

StatePtr BeFSExplorer::best_opened_state()
{
  // If we work in a DFS like manner, just forget about the opened_states. The random choices of random-dfs are made
  // within each state, by the strategy.
  if (_sg_mc_strategy != "uniform") {
    opened_states_.clear();
    State* candidate = stack_.back().get();
    while (not candidate->next_transition_guided().first.has_value()) {
      if (candidate->get_parent_state() != nullptr)
        candidate = candidate->get_parent_state();
      else
        return nullptr; // There is no one with something to do left
    }
    return candidate;

    // Else we are picking uniformly among opened_states
  } else {
    if (opened_states_.empty()) {
      XBT_DEBUG("No more opened state");
      return nullptr;
    }
    int guess          = xbt::random::uniform_int(0, static_cast<int>(opened_states_.size() - 1));
    StatePtr candidate = std::move(opened_states_[guess]);
    opened_states_.erase(opened_states_.begin() + guess);
    while (not candidate->next_transition_guided().first.has_value()) {
      XBT_DEBUG("Candidate state #%lu discarded because the next transition guided is -1", candidate->get_num());
      if (opened_states_.empty()) {
        XBT_DEBUG("No more opened state");
        return nullptr;
      }
      guess     = xbt::random::uniform_int(0, static_cast<int>(opened_states_.size() - 1));
      candidate = std::move(opened_states_[guess]);
      opened_states_.erase(opened_states_.begin() + guess);
    }
    return candidate;
  }
}

void BeFSExplorer::backtrack()
{
  XBT_VERB("Backtracking from %s", get_record_trace().to_string().c_str());
  XBT_DEBUG("%zu alternatives are yet to be explored:", opened_states_.size());

  auto last_explored_state = stack_.back();

  // Take the point with smallest distance
  auto backtracking_point = best_opened_state();

  // if no backtracking point, then set the stack_ to empty so we can end the exploration
  if (not backtracking_point) {
    XBT_DEBUG("No more opened point of exploration, the search will end");
    stack_.clear();
    last_explored_state->mark_to_delete();
    State::garbage_collect();
    return;
  }

  XBT_DEBUG("Backtracking to state #%lu at depth %lu", backtracking_point->get_num(), backtracking_point->get_depth());

  // We found a backtracking point, let's go to it
  backtrack_to_state(backtracking_point.get());
  this->restore_stack(backtracking_point);
  State::garbage_collect();
}

BeFSExplorer::BeFSExplorer(const std::vector<char*>& args, std::unique_ptr<Reduction> reduction)
    : ReductedExplorer(std::move(reduction))
{
  Exploration::initialize_remote_app(args);

  auto mode = reduction_->get_kind();
  xbt_assert(mode == ReductionMode::dpor || mode == ReductionMode::sdpor || mode == ReductionMode::odpor ||
                 mode == ReductionMode::none,
             "Reduction mode %s not supported yet by BeFS explorer", to_c_str(mode));
}

Exploration* create_befs_exploration(const std::vector<char*>& args, std::unique_ptr<Reduction> reduction)
{
  return new BeFSExplorer(args, std::move(reduction));
}

} // namespace simgrid::mc
