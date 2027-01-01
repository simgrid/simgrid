/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/api/states/SleepSetState.hpp"
#include "src/mc/api/Aid.hpp"
#include "src/mc/api/RemoteApp.hpp"
#include "src/mc/explo/Exploration.hpp"
#include "xbt/log.h"

#include <algorithm>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_sleepset, mc_state, "DFS exploration algorithm of the model-checker");

namespace simgrid::mc {

SleepSetState::SleepSetState(const RemoteApp& remote_app)
    : State(remote_app), sleep_set_(std::make_shared<const SleepSet>())
{
}

/* The sleep set of a child: the transitions explored from the parent before the incoming one, and those of the sleep
 * set of the parent, that are independent of the incoming transition. The map of the parent is shared when nothing
 * changes, and only copied at the first difference. */
std::shared_ptr<const SleepSetState::SleepSet> SleepSetState::child_sleep_set(const SleepSetState& parent,
                                                                              const TransitionPtr& incoming_transition)
{
  std::shared_ptr<SleepSet> copy;
  {
    std::lock_guard lock(opened_mutex_);
    for (auto const& transition : parent.opened_) {
      if (transition->aid_ == incoming_transition->aid_)
        break; // The same actor: dependent, and the transitions explored after it are not asleep
      if (not incoming_transition->dispatch_depends(transition.get())) {
        if (not copy)
          copy = std::make_shared<SleepSet>();
        copy->try_emplace(transition->aid_, transition);
      }
    }
  }
  for (auto it = parent.sleep_set_->begin(); it != parent.sleep_set_->end(); ++it) {
    if (incoming_transition->dispatch_depends(it->second.get())) {
      if (not copy) // The entries before this one are kept
        copy = std::make_shared<SleepSet>(parent.sleep_set_->begin(), it);
    } else if (copy) {
      copy->try_emplace(it->first, it->second);
    }
  }
  if (copy)
    return copy;
  return parent.sleep_set_;
}

SleepSetState::SleepSetState(const RemoteApp& remote_app, const StatePtr& parent_state,
                             const TransitionPtr& incoming_transition, bool set_actor_status)
    : State(remote_app, parent_state, incoming_transition, set_actor_status)
    , sleep_set_(child_sleep_set(*static_cast<SleepSetState*>(parent_state.get()), incoming_transition))
{
  mark_sleeping_actors_done();

  if (not sleep_set_->empty() and parent_state->has_correct_execution())
    this->register_as_correct(); // FIX ME
  // This is only working if the parent has been fully explored when creating this state
  // In other word, if we are doing any sort of BeFS, there are no good reason for this to work as intented
}

SleepSetState::SleepSetState(SplitTag tag, const SleepSetState& macro, size_t k)
    : State(tag, macro, k), sleep_set_(macro.sleep_set_at(k)), top_sleep_set_(k > 0 ? macro.top_sleep_set_ : nullptr)
{
  mark_sleeping_actors_done();
}

void SleepSetState::mark_sleeping_actors_done()
{
  // The sleeping actors that are enabled here must not be explored
  for (auto const& [aid, transition] : *sleep_set_)
    if (actors_to_run_.size() > aid.value() and actors_to_run_[aid.value()].has_value())
      actors_to_run_[aid.value()]->mark_done();
}

std::shared_ptr<const SleepSetState::SleepSet> SleepSetState::sleep_set_at(size_t k) const
{
  if (k == internal_transitions_.size() or top_sleep_set_ == sleep_set_) // Nothing removed along the chain
    return sleep_set_;
  std::shared_ptr<const SleepSet> sleep = top_sleep_set_;
  for (size_t l = 0; l < k; l++) {
    const Transition* t = internal_transitions_[l].get();
    if (std::ranges::none_of(*sleep, [t](auto const& entry) { return t->dispatch_depends(entry.second.get()); }))
      continue;
    auto copy = std::make_shared<SleepSet>();
    for (auto const& [aid, transition] : *sleep)
      if (not t->dispatch_depends(transition.get()))
        copy->try_emplace(aid, transition);
    sleep = std::move(copy);
  }
  return sleep;
}

bool SleepSetState::can_go_one_way() const
{
  return sleep_set_->empty() and Exploration::can_go_one_way();
}

void SleepSetState::add_arbitrary_transition(RemoteApp& remote_app)
{
  XBT_DEBUG("Adding arbitraty transition in state #%lu", get_num());
  if (can_go_one_way()) {
    XBT_DEBUG("Asking for one way");
    xbt_assert(not next_transition().has_value(),
               "State #%lu already has something to explore, why are we adding an arbitrary transition there?",
               get_num());
    remote_app.go_one_way(this);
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
    if (state->is_enabled() && not sleep_set_->contains(state->get_aid())) {
      actors.insert(actors.begin(), state->get_aid());
    }
  }
  return actors;
}

bool SleepSetState::is_actor_sleeping(Aid actor) const
{
  return sleep_set_->contains(actor);
}

} // namespace simgrid::mc
