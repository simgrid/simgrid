/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/api/states/SleepSetState.hpp"
#include "src/mc/api/Aid.hpp"
#include "src/mc/api/RemoteApp.hpp"
#include "src/mc/explo/Exploration.hpp"
#include "xbt/log.h"

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_sleepset, mc_state, "DFS exploration algorithm of the model-checker");

namespace simgrid::mc {

SleepSetState::SleepSetState(RemoteApp& remote_app) : State(remote_app) {}

SleepSetState::SleepSetState(RemoteApp& remote_app, StatePtr parent_state, TransitionPtr incoming_transition,
                             bool set_actor_status)
    : State(remote_app, parent_state, incoming_transition, set_actor_status)
{
  /* Copy the sleep set and eventually removes things from it: */
  /* For each actor in the previous sleep set, keep it if it is not dependent with current transition.
   * And if we kept it and the actor is enabled in this state, mark the actor as already done, so that
   * it is not explored*/
  for (size_t i = 0; i < static_cast<SleepSetState*>(parent_state.get())->opened_.size(); i++) {
    auto const& transition = static_cast<SleepSetState*>(parent_state.get())->opened_[i];
    XBT_DEBUG("At state #%lu, transition <Actor %d: %s> is contained in parent opened", get_num(),
              transition->aid_.c_val(), transition->to_string().c_str());
    if (not get_transition_in()->dispatch_depends(transition.get())) {
      XBT_DEBUG("sleep set @ state #%lu: transition <Actor %d: %s> added from parent opened set", get_num(),
                transition->aid_.c_val(), transition->to_string().c_str());
      sleep_add_and_mark(transition);
    }
    if (transition->aid_ == incoming_transition->aid_)
      break;
  }

  for (const auto& [aid, transition] : static_cast<SleepSetState*>(parent_state.get())->get_sleep_set()) {
    if (not get_transition_in()->dispatch_depends(transition.get())) {
      XBT_DEBUG("sleep set @ state #%lu: transition <Actor %d: %s> added from parent sleep set", get_num(),
                transition->aid_.c_val(), transition->to_string().c_str());
      sleep_add_and_mark(transition);
    }
  }

  if (not sleep_set_.empty() and parent_state->has_correct_execution())
    this->register_as_correct(); // FIX ME
  // This is only working if the parent has been fully explored when creating this state
  // In other word, if we are doing any sort of BeFS, there are no good reason for this to work as intented
}

bool SleepSetState::can_go_one_way() const
{
  return sleep_set_.empty() and Exploration::can_go_one_way();
}

void SleepSetState::add_arbitrary_transition(RemoteApp& remote_app)
{
  XBT_DEBUG("Adding arbitraty transition in state #%lu", get_num());
  if (can_go_one_way()) {
    XBT_DEBUG("Asking for one way");
    xbt_assert(not next_transition().has_value(),
               "State #%lu already has something to explore, why are we adding an arbitrary transition there?",
               get_num());
    remote_app.go_one_way();
    Aid aid = remote_app.get_aid_of_next_transition();
    if (not aid.has_value()) {
      xbt_assert(not Exploration::get_strategy()->best_transition_in(this, false).first.has_value());
      return; // No more enabled actors here
    }
    consider_one(aid);
  } else {
    Exploration::get_strategy()->consider_best_in(this);
  }
}

void SleepSetState::sleep_add_and_mark(TransitionPtr transition)
{
  XBT_DEBUG("Adding transition Actor %d:%s to the sleep set from parent state", transition->aid_.c_val(),
            transition->to_string().c_str());
  sleep_set_.try_emplace(transition->aid_, transition);
  if (actors_to_run_.size() > transition->aid_.value() and actors_to_run_[transition->aid_.value()].has_value()) {
    actors_to_run_[transition->aid_.value()]->mark_done();
  }
}

std::unordered_set<Aid> SleepSetState::get_sleeping_actors(Aid) const
{
  std::unordered_set<Aid> actors;
  for (const auto& [aid, _] : get_sleep_set()) {
    actors.insert(aid);
  }
  return actors;
}
std::vector<Aid> SleepSetState::get_enabled_minus_sleep() const
{
  std::vector<Aid> actors;
  for (const auto& state : actors_to_run_) {
    if (not state.has_value())
      continue;
    if (state->is_enabled() && not sleep_set_.contains(state->get_aid())) {
      actors.insert(actors.begin(), state->get_aid());
    }
  }
  return actors;
}

bool SleepSetState::is_actor_sleeping(Aid actor) const
{
  return std::find_if(sleep_set_.begin(), sleep_set_.end(), [=](const auto& pair) { return pair.first == actor; }) !=
         sleep_set_.end();
}

} // namespace simgrid::mc
