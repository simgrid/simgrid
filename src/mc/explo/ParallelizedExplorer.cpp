/* Copyright (c) 2014-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/explo/ParallelizedExplorer.hpp"
#include "src/mc/api/states/WutState.hpp"
#include "src/mc/explo/ReductedExplorer.hpp"
#include "src/mc/explo/odpor/Execution.hpp"
#include "src/mc/explo/reduction/ODPOR.hpp"
#include "src/mc/mc_config.hpp"
#include "src/mc/mc_exit.hpp"
#include "src/mc/mc_forward.hpp"
#include "src/mc/mc_record.hpp"

#include "src/mc/explo/reduction/DPOR.hpp"
#include "src/mc/explo/reduction/NoReduction.hpp"
#include "src/mc/explo/reduction/Reduction.hpp"
#include "src/mc/explo/reduction/SDPOR.hpp"

#include "xbt/asserts.h"
#include "xbt/log.h"
#include "xbt/random.hpp"

#include <algorithm>
#include <exception>
#include <functional>
#include <limits>
#include <locale>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_set>
#include <vector>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_parallel, mc, "Parallel exploration algorithm of the model-checker");

namespace simgrid::mc {

int ThreadLocalExplorer::explorer_count = 0;

RecordTrace ParallelizedExplorer::get_record_trace()
{
  return {}; // Is it required here?
}

RecordTrace get_record_trace_from_stack(stack_t& stack)
{
  RecordTrace res;

  if (const auto trans = stack.back()->get_transition_out(); trans != nullptr)
    res.push_back(trans.get());
  for (const auto* state = stack.back().get(); state != nullptr; state = state->get_parent_state())
    if (state->get_transition_in() != nullptr)
      res.push_front(state->get_transition_in().get());

  return res;
}

void ParallelizedExplorer::TreeHandler(StatePtr initial_state)
{
  long traces_count = 0;
  // This local counter will repreent the number of things in opened_heads_ + the number of currently working Explorer
  int remaining_todo = 1; // The intial state

  // While there is something in opened_heads_ OR an Explorer is working
  while (remaining_todo > 0) {

    XBT_DEBUG("[tid:TreeHandler] New round of tree handling! There are currently %d remaining todo", remaining_todo);

    Reduction::RaceUpdate* to_apply; // = races_list_.pop();

    unsigned long best_state_num = State::get_leftest_state_num();

    to_apply = races_list_.pop_best([=](auto race) {
      return race != nullptr and race->get_last_explored_state() != nullptr and
             race->get_last_explored_state()->get_num() == best_state_num;
    });

    if (to_apply == nullptr) {
      // An Explorer reached a bug! We need to terminate the exploration ASAP
      XBT_DEBUG("[tid:TreeHandler] The exploration has been terminated by an explorer");
      break;
    }

    // The race correspond to an explorer finishing, so we decrement the count
    remaining_todo--;
    XBT_DEBUG("[tid:TreeHandler] Received a race update! Going to apply it");

    // Warn the tree the explorer finished exploring this branch and eventually resume some insertions
    try {
      if (to_apply->get_last_explored_state() != nullptr)
        to_apply->get_last_explored_state()->on_branch_completion();
    } catch (StatesToVisit& ve) {
      for (auto state_it = ve.to_visit.rbegin(); state_it != ve.to_visit.rend(); state_it++) {
        XBT_DEBUG("[tid:TreeHandler] Pushing state %lu in the queue", (*state_it)->get_num());
        opened_heads_.push((*state_it).get());
        remaining_todo++;
      }
    }

    std::vector<StatePtr> new_opened;
    remaining_todo +=
        reduction_->apply_race_update(Exploration::get_instance()->get_remote_app(), to_apply, &new_opened);
    XBT_DEBUG("[tid:TreeHandler] The update contained %zu new states, so now there are %d remaining todo",
              new_opened.size(), remaining_todo);

    for (auto state_it = new_opened.rbegin(); state_it != new_opened.rend(); state_it++) {
      XBT_DEBUG("[tid:TreeHandler] Pushing state %lu in the queue", (*state_it)->get_num());
      opened_heads_.push((*state_it).get());
    }

    if (to_apply->get_last_explored_state() != nullptr)
      to_apply->get_last_explored_state()->mark_to_delete();
    reduction_->delete_race_update(to_apply);

    State::garbage_collect();
    traces_count++;
    if (traces_count % 1000 == 0)
      XBT_INFO("About %ld traces have been explored so far. Remaining todo: %d (with %.3e states remaining in memory "
               "and %.3e already freed)",
               traces_count, remaining_todo, (double)State::get_in_memory_states(),
               (double)(State::get_expanded_states() - State::get_in_memory_states()));

    if (traces_count % 1000 == 0) {
      opened_heads_.sort();
      races_list_.sort();
    }

    if (_sg_mc_eta_steps != 0 and traces_count % abs(_sg_mc_eta_steps) == 0)
      XBT_INFO(
          "Explored a total of %.5e/%.5e states. Hence %3.2f completion rate", (double)State::get_expanded_states(),
          initial_state->get_expected_total_children(),
          std::min(99.99, 100.0 * (double)State::get_expanded_states() / initial_state->get_expected_total_children()));
  }

  // Once we left the main loop, poison the explorers
  for (int i = 0; i < number_of_threads; i++)
    opened_heads_.push(nullptr);
}

void ThreadLocalExplorer::backtrack_to_state(State* to_visit)
{
  Exploration::get_instance()->backtrack_remote_app_to_state(get_remote_app(), to_visit);
}

void ThreadLocalExplorer::check_deadlock()
{
  if (stack.back()->is_deadlock()) {
    get_remote_app().display_deadlock();
    throw McWarning(ExitStatus::DEADLOCK);
  }
}

void ExplorerHandler(ThreadLocalExplorer* local_explorer, ExitStatus* exploration_result)
{
  XBT_DEBUG("Lauching Explorer %d", local_explorer->get_explorer_id());

  // Local explorer containing the remote app for this thread
  // ThreadLocalExplorer local_explorer(args);
  // local_explorer.reduction_algo = reduction_algo_;
  // local_explorer.opened_heads   = opened_heads_;
  // local_explorer.races_list     = races_list_;

  XBT_DEBUG("[tid:Explorer %d] RemoteApp created", local_explorer->get_explorer_id());

  // Base case is success
  *exploration_result = ExitStatus::SUCCESS;

  try {
    Explorer(*local_explorer);

  } catch (McWarning& error) {
    // An error occured while exploring
    // We need to tell the Tree Handler to stop immediately
    XBT_DEBUG("[tid:Explorer %d] An error has been found!", local_explorer->get_explorer_id());
    local_explorer->races_list->push(nullptr);

    *exploration_result = error.value;
  } catch (const McDataRace& race) {
    // Report the race from this thread, which owns the corresponding stack, and stop the Tree Handler
    static std::mutex report_mutex; // Keeps each report in one piece if several explorers find a race at once
    {
      const std::scoped_lock lock(report_mutex);
      Exploration::log_data_race(race, get_record_trace_from_stack(local_explorer->stack));
    }
    local_explorer->races_list->push(nullptr);

    *exploration_result = race.value;
  }

  // close the connection properly: remember that the exploration might not be over if another explorer found an error
  local_explorer->get_remote_app().finalize_app();
}

void Explorer(ThreadLocalExplorer& local_explorer)
{

  // Loading the local data regarding this thread and the exploration
  auto opened_heads_   = local_explorer.opened_heads;
  auto races_list_     = local_explorer.races_list;
  auto reduction_algo_ = local_explorer.reduction_algo;

  // While true -> we leave when receiving a poisoned value (nullptr)
  while (true) {

    XBT_DEBUG("[tid: Explorer %d] Let's grab something to work on shall we?", local_explorer.get_explorer_id());

    StatePtr to_visit;

    unsigned long best_state_num = State::get_leftest_state_num();

    to_visit = opened_heads_->pop_best(
        [best_state_num](auto state) { return state != nullptr and state->get_num() == best_state_num; });

    if (to_visit == nullptr) {
      XBT_DEBUG("[tid:Explorer %d] Drinking the Kool-Aid sent by the TreeHandler! See ya",
                local_explorer.get_explorer_id());
      break;
    }

    XBT_VERB("[tid: Explorer %d] Found a next candidate to visit: state #%lu!", local_explorer.get_explorer_id(),
             to_visit->get_num());

    // Backtrack to to_visit, and restore stack/execution
    local_explorer.backtrack_to_state(to_visit.get());

    local_explorer.stack.clear();
    local_explorer.execution_seq = odpor::Execution();

    StatePtr current_state = to_visit;
    local_explorer.stack.emplace_front(current_state);
    // condition corresponds to reaching initial state
    while (current_state->get_parent_state() != nullptr) {
      current_state = current_state->get_parent_state();
      local_explorer.stack.emplace_front(current_state);
    }
    XBT_DEBUG("[tid: Explorer %d] Replaced stack with %s", local_explorer.get_explorer_id(),
              get_record_trace_from_stack(local_explorer.stack).to_string().c_str());
    for (auto iter = std::next(local_explorer.stack.begin()); iter != local_explorer.stack.end(); ++iter) {
      XBT_DEBUG("... taking transition <Actor %d: %s> from state %lu to reconstitute the execution sequence",
                (*iter)->get_transition_in()->aid_.c_val(), (*iter)->get_transition_in()->to_string().c_str(),
                (*iter)->get_num());
      local_explorer.execution_seq.push_transition((*iter)->get_transition_in());
    }

    // Explore until reaching a leaf
    bool do_explore = true;
    while (do_explore) {
      State* state = local_explorer.stack.back().get();

      const Aid next = reduction_algo_->next_to_explore(local_explorer.execution_seq, &local_explorer.stack);

      if (not next.has_value()) {
        // It can be: a leaf, a deadlock or a stop caused by reduction (eg. by sleep set)

        XBT_VERB("[tid: Explorer %d] %lu actors remain, but none of them need to be interleaved (depth %zu).",
                 local_explorer.get_explorer_id(), state->get_actor_count(), local_explorer.stack.size() + 1);
        local_explorer.check_deadlock(); // DEADLOCK CASE

        // Compute the race when reaching a leaf, and push it in the shared structure
        Reduction::RaceUpdate* todo_updates =
            reduction_algo_->races_computation(local_explorer.execution_seq, &local_explorer.stack);
        // pop/push on boost lockfree queue returns true iff the pop worked; a while loop is required by spec.

        races_list_->push(todo_updates);

        if (state->get_actor_count() == 0) {
          // LEAF CASE
          local_explorer.explored_traces++;

          local_explorer.get_remote_app().finalize_app();
          XBT_VERB("[tid: Explorer %d] Execution came to an end at %s", local_explorer.get_explorer_id(),
                   get_record_trace_from_stack(local_explorer.stack).to_string().c_str());
          XBT_VERB("[tid: Explorer %d] (state: %lu, depth: %zu, %lu explored traces)", local_explorer.get_explorer_id(),
                   state->get_num(), local_explorer.stack.size(), local_explorer.explored_traces);
        }

        do_explore = false;
        continue;
      }

      // If there is a next, explore it

      xbt_assert(state->is_actor_enabled(next));
      if (not local_explorer.get_remote_app().is_one_way())
        if (auto sequence = Exploration::get_known_sequence(*state, next); not sequence.steps.empty())
          local_explorer.get_remote_app().execute_sequence(sequence);
      auto executed_transition = state->execute_next(next, local_explorer.get_remote_app());

      XBT_VERB("[tid: Explorer %d] Executed %d: %.60s (stack depth: %zu, state: %lu)", local_explorer.get_explorer_id(),
               state->get_transition_out()->aid_.c_val(), state->get_transition_out()->to_string().c_str(),
               local_explorer.stack.size(), state->get_num());

      local_explorer.visited_states_count++;

      auto next_state = reduction_algo_->state_create(local_explorer.get_remote_app(), state, executed_transition);

      reduction_algo_->on_backtrack(state);

      local_explorer.stack.emplace_back(std::move(next_state));
      local_explorer.execution_seq.push_transition(std::move(executed_transition));
      local_explorer.race_detector.check(local_explorer.execution_seq,
                                         local_explorer.get_remote_app().get_replayed_traces());
    }

    XBT_DEBUG("[tid: Explorer %d] Ended exploration, going to wait for next state. (%lu explored traces so far)",
              local_explorer.get_explorer_id(), local_explorer.explored_traces);
  }

  // Do some logging that makes sens for now since there is only one thread

  XBT_INFO("[tid: Explorer %d] Parallel exploration ended. This explored visited %lu traces and %lu states "
           "visited overall",
           local_explorer.get_explorer_id(), local_explorer.explored_traces, local_explorer.visited_states_count);
  Exploration::get_instance()->log_state();
}

void ParallelizedExplorer::run()
{
  XBT_INFO("Start a Parallel exploration with %d threads. Reduction is: %s.", number_of_threads,
           to_c_str(reduction_->get_kind()));

  one_way_disabled_ = true;

  auto initial_state = reduction_->state_create(get_remote_app());

  one_way_disabled_ = false;

  /* Get an enabled actor and insert it in the interleave set of the initial state */
  XBT_DEBUG("Initial state. %lu actors to consider", initial_state->get_actor_count());

  opened_heads_.push(initial_state.get());

  thread_results_.resize(number_of_threads);

  for (int i = 0; i < number_of_threads; i++) {
    local_explorers_.emplace_back(std::make_shared<ThreadLocalExplorer>(args_));
    local_explorers_[i]->opened_heads   = &opened_heads_;
    local_explorers_[i]->races_list     = &races_list_;
    local_explorers_[i]->reduction_algo = reduction_.get();
  }

  // Create the explorers
  for (int i = 0; i < number_of_threads; i++) {
    thread_pool_.emplace_back(ExplorerHandler, local_explorers_[i].get(), &thread_results_[i]);
    // ExplorerHandler, std::ref(args_), reduction_algo_.get(), &opened_heads_,
    //	     &races_list_, &thread_results_[i]);
  }

  TreeHandler(initial_state);

  for (int i = 0; i < number_of_threads; i++) {
    thread_pool_[i].join();
  }

  // Terminate the original remote_app from the main explorer
  // get_remote_app().terminate_one_way();
  get_remote_app().finalize_app();

  for (auto result : thread_results_)
    if (result != ExitStatus::SUCCESS)
      throw McWarning(result);

  long unsigned total_traces = 0;
  for (const auto& explo : local_explorers_)
    total_traces += explo->explored_traces;

  if (WutState::state_with_remaining_work.size() != 0) {
    XBT_CRITICAL("There are still states with things to be inserted later, the algorithm shouldn't be exiting yet!!");
    for (auto s : WutState::state_with_remaining_work)
      XBT_CRITICAL("\t%lu", s);
  }

  XBT_INFO("Parallel exploration ended. %lu explored traces overall", total_traces);
}

ParallelizedExplorer::ParallelizedExplorer(const std::vector<char*>& args, std::unique_ptr<Reduction> reduction)
    : ReductedExplorer(std::move(reduction)), args_(args)
{
  Exploration::initialize_remote_app(args);

  xbt_assert(reduction_ != nullptr,
             "You must provide a reduction to the Parallel exploration, even ReductionMode::none");
  auto mode = reduction_->get_kind();
  xbt_assert(mode == ReductionMode::dpor || mode == ReductionMode::sdpor || mode == ReductionMode::odpor ||
                 mode == ReductionMode::none,
             "Reduction mode %s not supported yet by Parallel explorer", to_c_str(mode));
}

Exploration* create_parallelized_exploration(const std::vector<char*>& args, std::unique_ptr<Reduction> reduction)
{
  return new ParallelizedExplorer(args, std::move(reduction));
}

} // namespace simgrid::mc
