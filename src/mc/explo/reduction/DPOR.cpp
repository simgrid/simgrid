/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/explo/reduction/DPOR.hpp"
#include "src/mc/api/RemoteApp.hpp"
#include "src/mc/api/states/SleepSetState.hpp"
#include "src/mc/explo/Exploration.hpp"
#include "src/mc/mc_forward.hpp"

#include "xbt/log.h"
#include <cstddef>
#include <memory>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_dpor, mc_reduction, "Dynamic partial order reduction algorithm");

namespace simgrid::mc {

std::optional<EventHandle> DPOR::max_dependent_dpor(const odpor::Execution& S, EventHandle limit, const State* s, Aid p)
{

  if (limit == 0)
    return {};

  auto next_transition_of_p = s->get_transition_in().get();
  for (EventHandle i = limit; i > 0; i--) {
    auto past_transition = S.get_transition_for_handle(i - 1);

    if (past_transition->dispatch_depends(next_transition_of_p) &&
        past_transition->can_be_co_enabled(next_transition_of_p) && not S.happens_before_process(i - 1, p, limit))
      return i - 1;
  }

  return {};
}

std::unordered_set<Aid> DPOR::compute_ancestors(const odpor::Execution& S, EventHandle limit, stack_t* state_stack,
                                                Aid p, EventHandle i)
{

  XBT_DEBUG("Computing the ancestors of aid %d before event %u", p.c_val(), i);
  auto E = std::unordered_set<Aid>();
  for (const auto& state : (*state_stack)[i]->get_actors_list()) {
    if (not state.has_value() || not state.value().is_enabled())
      continue;
    Aid q = state.value().get_aid();
    if (q == p) {
      E.insert(q);
      continue;
    }

    for (EventHandle j = i + 1; j < limit - 1; j++) {
      if (q == S.get_actor_with_handle(j) && S.happens_before_process(j, p, limit)) {
        E.insert(q);
        break;
      }
    }
  }

  return E;
}

Reduction::RaceUpdate* DPOR::races_computation(odpor::Execution& E, stack_t* S, std::vector<StatePtr>* opened_states)
{
  XBT_DEBUG("Doing the race computation phase with a stack of size %zu and an execution of size %zu", S->size(),
            E.size());

  const State* last_state = S->back().get();
  // let's look for all the races but only at the end
  if (last_state->has_enabled_actors())
    return new RaceUpdate();

  auto updates = new RaceUpdate();

  for (std::size_t i = 1; i < S->size(); i++) {
    StatePtr s = (*S)[i];
    // With persistency, we only need to test the race detection for the lastly taken proc
    Aid proc = s->get_transition_in()->aid_;
    if (std::optional<EventHandle> opt_j = max_dependent_dpor(E, static_cast<unsigned int>(i - 1), s.get(), proc);
        opt_j.has_value()) {
      EventHandle j                       = opt_j.value();
      std::unordered_set<Aid> ancestors   = compute_ancestors(E, static_cast<unsigned int>(i - 1), S, proc, j);
      // note: computing the whole set is necessary with guiding strategy

      updates->add_element((*S)[j], std::move(ancestors));
    }
  }
  return updates;
}

unsigned long DPOR::apply_race_update(RemoteApp& remote_app, Reduction::RaceUpdate* updates,
                                      std::vector<StatePtr>* opened_states)
{

  auto dpor_updates        = static_cast<RaceUpdate*>(updates);
  unsigned long nb_updates = 0;
  XBT_DEBUG("%zu updates to be considered", dpor_updates->get_value().size());
  for (auto& [state, ancestors] : dpor_updates->get_value()) {
    if (not ancestors.empty()) {
      Aid considered = Exploration::get_strategy()->ensure_one_considered_among_set_in(state.get(), ancestors);
      XBT_DEBUG("Enabling the considered actor %d in state #%lu", considered.c_val(), state->get_num());
      if (not considered.has_value())
        continue; // Do not create a new state if the actor was already created before
      StatePtr(new SleepSetState(remote_app, state,
                                 new Transition(Transition::Type::UNKNOWN, considered,
                                                state->get_actor_at(considered).get_times_considered()),
                                 false),
               true);
    } else {
      state->consider_all();
      for (auto const& actor : state->get_actors_list())
        if (actor.has_value())
          if (state->get_children_state_of_aid(actor->get_aid(), actor->get_times_considered()) == nullptr)
            StatePtr(new SleepSetState(
                         remote_app, state,
                         new Transition(Transition::Type::UNKNOWN, actor->get_aid(), actor->get_times_considered()),
                         false),
                     true);
    }

    if (opened_states != nullptr) {
      opened_states->emplace_back(state);
      nb_updates++;
    }
  }
  return nb_updates;
}

StatePtr DPOR::state_create(RemoteApp& remote_app, StatePtr parent_state, TransitionPtr incoming_transition)
{
  auto res             = Reduction::state_create(remote_app, parent_state, incoming_transition);
  auto sleep_set_state = static_cast<SleepSetState*>(res.get());

  sleep_set_state->add_arbitrary_transition(remote_app);

  return res;
}

Aid DPOR::next_to_explore(odpor::Execution& E, stack_t* S)
{
  if (not S->back()->has_todo_actors())
    return Aid::INVALID;
  return S->back()->next_transition_guided().first;
}

} // namespace simgrid::mc
