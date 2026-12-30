/* Copyright (c) 2008-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/explo/reduction/ODPOR.hpp"
#include "src/mc/api/states/WutState.hpp"
#include "src/mc/explo/Exploration.hpp"
#include "src/mc/explo/reduction/Reduction.hpp"
#include "src/mc/transition/Transition.hpp"
#include "xbt/asserts.h"
#include "xbt/log.h"

#include "src/mc/api/states/SleepSetState.hpp"
#include "src/mc/api/states/State.hpp"
#include <memory>
#include <utility>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_odpor, mc_reduction, "Logging specific to the odpor reduction");

namespace simgrid::mc {

Reduction::RaceUpdate* ODPOR::races_computation(odpor::Execution& E, stack_t* S, std::vector<StatePtr>* opened_states)
{
  // ODPOR only looks for race on the maximal executions
  if (const State* s = S->back().get(); s->has_enabled_actors())
    return new RaceUpdate();

  auto updates = new RaceUpdate();
  /**
   * ODPOR Race Detection Procedure:
   *
   * For each reversible race in the current execution, we note if there are any continuations `C` equivalent to that
   * which would reverse the race that have already either a) been searched by ODPOR or b) been *noted* to be searched
   * by the wakeup tree at the appropriate reversal point, either as `C` directly or an as equivalent to `C`
   * ("eventually looks like C", viz. the `~_E` relation)
   */
  XBT_DEBUG("Going to compute all the reversible races (size stack: %zu) on sequence (size sequence: %zu) \n%s",
            S->size(), E.size(), E.get_one_string_textual_trace().c_str());
  for (auto e_prime = static_cast<odpor::Execution::EventHandle>(0); e_prime < E.size(); ++e_prime) {
    if (E.get_event_with_handle(e_prime).has_race_been_computed())
      continue;

    XBT_VERB("Computing reversible races of Event `%u`", e_prime);
    for (const auto e : E.get_reversible_races_of(e_prime)) {
      xbt_assert((*S)[e] != nullptr and (*S)[e_prime] != nullptr);

      XBT_DEBUG("... racing event `%u``", e);
      XBT_DEBUG("... race between event `%u`:%s and event `%u`:%s", e_prime,
                E.get_transition_for_handle(e_prime)->to_string().c_str(), e,
                E.get_transition_for_handle(e)->to_string().c_str());

      auto prev_state = static_cast<WutState*>((*S)[e].get());
      // A macro-state appears once per position in the stack: find the position of e in it
      size_t position = 0;
      while (position < e && (*S)[e - position - 1].get() == prev_state)
        position++;

      auto actor_after_e = E.get_transition_for_handle(e)->aid_;
      auto sleeping      = prev_state->get_sleeping_actors_at(position, actor_after_e);

      if (auto v = E.get_odpor_extension_from(e, e_prime, sleeping); v.has_value()) {
        updates->add_element(prev_state, prev_state->get_internal_transitions().size() - position, std::move(*v));
        XBT_DEBUG("... ... work will be added at state #%lu (position %zu)", prev_state->get_num(), position);
      }
    }
    E.get_event_with_handle(e_prime).consider_races();
    (*S)[e_prime + 1]->mark_incoming_races_computed();
  }
  updates->last_explored_state_ = S->back().get();
  XBT_DEBUG("Packing a total of %zu race updates", updates->get_value().size());
  return updates;
}

unsigned long ODPOR::apply_race_update(RemoteApp& remote_app, Reduction::RaceUpdate* updates,
                                       std::vector<StatePtr>* opened_states)
{

  unsigned long nb_updates = 0;
  auto odpor_updates       = static_cast<RaceUpdate*>(updates);
  XBT_DEBUG("Applying the %zu received race updates", odpor_updates->get_value().size());
  for (auto& [state, distance, seq] : odpor_updates->get_value()) {
    XBT_DEBUG("Going to insert sequence\n%s", odpor::one_string_textual_trace(seq).c_str());
    XBT_DEBUG("... at state #%lu (distance %zu to its bottom)", state->get_num(), distance);
    const auto inserted_state = static_cast<WutState*>(state.get())->insert_into_tree(seq, remote_app, distance);
    if (inserted_state != nullptr) {
      XBT_DEBUG("... ended up adding work to do at state #%lu", inserted_state->get_num());

      if (opened_states != nullptr)
        opened_states->push_back(inserted_state);
      nb_updates++;
    }
  }
  return nb_updates;
}

/* A state of the branch is fused into a macro-state when its outgoing transition is an atomic, and nothing else is to
 * be explored from it: no other child, no todo actor, no sequence of the current races to insert there. */
static bool is_fusable(const WutState* s, std::vector<ODPOR::RaceUpdate::Insertion> const& insertions)
{
  const auto out = s->get_transition_out();
  return out != nullptr && out->type_ == Transition::Type::ATOMIC && s->get_opened_transitions().size() == 1 &&
         s->direct_children() == 1 && not s->has_todo_actors() && not s->has_state_factory() &&
         s->get_parent_state() != nullptr && s->get_internal_transitions().empty() &&
         std::ranges::none_of(insertions, [s](auto const& insertion) { return insertion.state.get() == s; });
}

void ODPOR::compact(stack_t& stack, size_t first, Reduction::RaceUpdate* updates)
{
  if (not _sg_mc_macro_states)
    return;
  auto const& insertions = static_cast<RaceUpdate*>(updates)->get_value();
  // The bottom of a macro-state can be any state, the last one of the stack included
  for (size_t k = first + 1; k + 1 < stack.size();) {
    auto* top = static_cast<WutState*>(stack[k].get());
    if (not is_fusable(top, insertions)) {
      k++;
      continue;
    }
    const Aid actor = top->get_transition_out()->aid_;
    std::vector<WutState*> chain;
    size_t j = k;
    for (; j + 1 < stack.size(); j++) {
      auto* s = static_cast<WutState*>(stack[j].get());
      if (not is_fusable(s, insertions) || s->get_transition_out()->aid_ != actor)
        break;
      chain.push_back(s);
    }
    WutState::fuse(chain, *static_cast<WutState*>(stack[j].get()));
    k = j + 1;
  }
}

Aid ODPOR::next_to_explore(odpor::Execution& E, stack_t* S)
{
  auto s           = S->back().get();
  const Aid next   = Exploration::get_strategy()->next_transition_in(s).first;

  // xbt_assert(not next.has_value() || s->is_actor_enabled(next), "ODPOR wants to execute a disabled transition!");

  return next;
}
StatePtr ODPOR::state_create(RemoteApp& remote_app, StatePtr parent_state, TransitionPtr incoming_transition)
{
  StatePtr new_state;
  if (parent_state == nullptr) {
    new_state = StatePtr(new WutState(remote_app), true);
    static_cast<WutState*>(new_state.get())->give_ownership_to_explorers();
  }

  else {
    if (auto existing_state =
            parent_state->get_children_state_of_aid(incoming_transition->aid_, incoming_transition->times_considered_);
        existing_state != nullptr) {
      if (not existing_state->has_been_initialized()) {
        existing_state->update_incoming_transition_explicitly(incoming_transition);
        existing_state->initialize(remote_app);
        if (not existing_state->next_transition().has_value())
          static_cast<SleepSetState*>(existing_state.get())->add_arbitrary_transition(remote_app);
      }
      return existing_state;
    }

    // The state doesn't exist yet
    new_state = StatePtr(new WutState(remote_app, parent_state, incoming_transition), true);

    auto incoming_actor = parent_state->get_actor_at(incoming_transition->aid_);
    if (incoming_actor.get_times_considered() == 1 and incoming_actor.has_more_to_consider())
      // This is the first time a transition with multiple variants is being considered here:
      // => let's add all the variations now, if it's not already the case
      for (int i = 2; i < incoming_actor.get_max_considered(); i++) {
        if (parent_state->get_children_state_of_aid(incoming_transition->aid_, i) == nullptr) {
          TransitionPtr transition(new Transition(incoming_transition->type_, incoming_transition->aid_, i));
          StatePtr(new WutState(remote_app, parent_state, transition, false));
        }
      }
  }
  static_cast<SleepSetState*>(new_state.get())->add_arbitrary_transition(remote_app);
  return new_state;
}

void ODPOR::on_backtrack(State*) {}

void ODPOR::consider_best(StatePtr state)
{
  Exploration::get_strategy()->consider_best_in(state.get());
}

} // namespace simgrid::mc
