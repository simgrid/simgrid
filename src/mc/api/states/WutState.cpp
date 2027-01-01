/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/api/states/WutState.hpp"
#include "src/mc/api/RemoteApp.hpp"
#include "src/mc/explo/Exploration.hpp"
#include "src/mc/explo/odpor/Execution.hpp"
#include "src/mc/explo/odpor/WakeupTree.hpp"
#include "src/mc/mc_config.hpp"
#include "src/mc/mc_forward.hpp"
#include "src/mc/transition/Transition.hpp"
#include "xbt/asserts.h"
#include "xbt/log.h"
#include <algorithm>
#include <memory>
#include <mutex>
#include <utility>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_wutstate, mc_state, "States using wakeup tree for ODPOR algorithm");

namespace simgrid::mc {

std::set<unsigned long> WutState::state_with_remaining_work = {};

WutState::~WutState() = default;

/* Whether the next transition of the current position covers the beginning of w: either it is an initial of w, which
 * is then removed from w, or it is independent of w */
static bool covers(odpor::PartialExecution& w, const TransitionPtr& next_E_p)
{
  const Aid p = next_E_p->aid_;
  XBT_DEBUG("... considering state after transition Actor %d:%s as a candidate", p.c_val(),
            next_E_p->to_string().c_str());

  const auto action_by_p_in_w = std::ranges::find_if(w, [p](const auto& action) { return action->aid_ == p; });

  // Is `p in `I_[E](w)`?
  if (odpor::Execution::is_initial_after_execution_of(w, p)) {
    // Remove `p` from w and continue with this node

    // INVARIANT: If `p` occurs in `w`, it had better refer to the same
    // transition referenced by `v`. Unfortunately, we have two
    // sources of truth here which can be manipulated at the same
    // time as arguments to the function. If ODPOR works correctly,
    // they should always refer to the same value; but as a sanity check,
    // we have an assert that tests that at least the types are the same.
    xbt_assert(action_by_p_in_w != w.end(), "Invariant violated: actor `p` "
                                            "is claimed to be an initial after `w` but is "
                                            "not actually contained in `w`. This indicates that there "
                                            "is a bug computing initials");
    xbt_assert((*action_by_p_in_w)->type_ == next_E_p->type_,
               "Invariant violated: `v` claims that actor `%d` executes '%s' while "
               "`w` claims that it executes '%s'. These two partial executions both "
               "refer to `next_[E](p)`, which should be the same",
               p.c_val(), next_E_p->to_string(false).c_str(), (*action_by_p_in_w)->to_string(false).c_str());
    w.erase(action_by_p_in_w);
    return true;
  }

  // Is `E ⊢ p ◇ w`?
  if (odpor::Execution::is_independent_with_execution_of(w, next_E_p)) {
    // Nothing to remove, we simply move on

    // INVARIANT: Note that it is impossible for `p` to be
    // excluded from the set `I_[E](w)` BUT ALSO be contained in
    // `w` itself if `E ⊢ p ◇ w` (intuitively, the fact that `E ⊢ p ◇ w`
    // means that are able to move `p` anywhere in `w` IF it occurred, so
    // if it really does occur we know it must then be an initial).
    // We assert this is the case here
    xbt_assert(action_by_p_in_w == w.end(),
               "Invariant violated: We claimed that actor `%d` is not an initial "
               "after `w`, yet it's independent with all actions of `w` AND occurs in `w`."
               "This indicates that there is a bug computing initials",
               p.c_val());
    return true;
  }
  return false;
}

StatePtr WutState::insert_into_tree(odpor::PartialExecution& w, RemoteApp& remote_app, size_t distance)
{
  // The insertion point is given by its distance to the bottom of this macro-state (0 for a plain state), which does
  // not change when the macro-state is split: the positions moved to a new parent are found again by going up.
  WutState* state = this;
  while (distance > state->internal_transitions_.size()) {
    distance -= state->internal_transitions_.size() + 1;
    state = static_cast<WutState*>(state->get_parent_state());
  }
  size_t k = state->internal_transitions_.size() - distance; // Position in state, from its top

  // Go down the tree as long as an existing child covers the beginning of w. The states are not copied to smart
  // pointers on the way, as only the thread that inserts the sequences removes states from the tree.
  while (true) {
    XBT_DEBUG("Inserting at state #%lu (position %zu) sequence\n%s", state->get_num(), k,
              odpor::one_string_textual_trace(w).c_str());

    if (w.empty())
      return nullptr;

    // If we exceeded the max depth, we won't explore anyway so skip this race
    if (size_t max = _sg_mc_max_depth; max > 0 && state->get_depth() - state->internal_transitions_.size() + k >= max) {
      XBT_DEBUG("Don't insert TODO work since it would exceed the depth");
      return nullptr;
    }

    // Inside a macro-state, the only child of an internal state is its internal transition
    if (k < state->internal_transitions_.size()) {
      if (covers(w, state->internal_transitions_[k])) {
        k++;
        continue;
      }
      state = state->split_at(k);
      break;
    }

    // We want to insert something in a subtree currently being explored.
    // Let's put that execution somewhere else for now, we will proceed later.
    if (state->owned_by_the_explorers_ && _sg_mc_explore_algo == "parallel") {
      state->to_be_inserted_.push_back(std::move(w));
      state_with_remaining_work.emplace(state->get_num());
      return nullptr;
    }

    bool handled   = false;
    WutState* next = nullptr;
    std::unique_lock lock(opened_mutex_);
    for (const auto& t : state->opened_) {
      if (handled)
        break;
      auto* child = static_cast<WutState*>(state->children_states_[t->aid_.value()][t->times_considered_].get());
      // get_transition_in() returns a copy, which holds the transition, as an explorer may replace it in the child
      if (child != nullptr && covers(w, child->get_transition_in())) {
        next = child;
        handled = true;
      }
    }
    lock.unlock();
    if (next == nullptr)
      break;
    state = next;
    k     = 0;
  }

  // No child covers the beginning of w: create a chain of states for it, each of them being owned by its parent
  WutState* last  = state;
  WutState* first = nullptr;
  for (const auto& transition : w) {
    XBT_DEBUG("Creating state after actor %d in parent state %lu", transition->aid_.c_val(), last->get_num());
    last = new WutState(remote_app, last, transition, false);
    if (first == nullptr)
      first = last;
  }

  // We need to mark the option of the first state as TODO in order to take this branch at some point
  // but this can only be done if the actor status is set
  // Also, we do this AFTER creating a child: this way the initialize will happen the transition already in opened_
  if (state->actor_status_set_)
    state->actors_to_run_[w.front()->aid_.value()]->mark_todo();

  // The explorer taking the last state initializes the whole chain: the later insertions reaching the chain wait for
  // the end of its exploration, instead of creating another branch that a second explorer would initialize at the same
  // time
  first->give_ownership_to_explorers();
  return last;
}

std::unordered_map<unsigned long, StatePtr> WutState::fused_states_;

void WutState::fuse(std::vector<WutState*> const& chain, WutState& bottom)
{
  XBT_DEBUG("Fusing the %zu states from state #%lu into state #%lu", chain.size(), chain.front()->get_num(),
            bottom.get_num());
  bottom.top_sleep_set_ = chain.front()->sleep_set_;
  if (_sg_mc_debug)
    for (WutState* s : chain)
      fused_states_.try_emplace(s->get_num(), s);
  bottom.absorb(std::vector<State*>(chain.begin(), chain.end()));
}

/* With model-check/debug, compares a state computed from a macro-state to the one that it replaces */
static void check_against_fused(const WutState& computed, unsigned long num,
                                std::unordered_map<unsigned long, StatePtr> const& fused)
{
  auto it = fused.find(num);
  if (it == fused.end())
    return;
  const auto* original = static_cast<const WutState*>(it->second.get());
  xbt_assert(original->get_sleeping_actors(Aid::INVALID) == computed.get_sleeping_actors(Aid::INVALID),
             "The sleep set computed for state #%lu differs from the one of the fused state", num);
  // A state created uninitialized by insert_into_tree gets its statuses in initialize(), which does not mark its
  // sleeping actors done, unlike the constructors of SleepSetState: their done flag is not compared
  const auto sleeping = computed.get_sleeping_actors(Aid::INVALID);
  auto const& a       = original->get_actors_list();
  auto const& b       = computed.get_actors_list();
  for (size_t i = 0; i < std::max(a.size(), b.size()); i++) {
    const bool in_a = i < a.size() and a[i].has_value();
    const bool in_b = i < b.size() and b[i].has_value();
    xbt_assert(in_a == in_b, "Actor %zu exists in only one of the computed and fused states #%lu", i, num);
    if (not in_a)
      continue;
    const bool asleep = sleeping.contains(a[i]->get_aid());
    xbt_assert(a[i]->is_enabled() == b[i]->is_enabled() and (asleep or a[i]->is_done() == b[i]->is_done()) and
                   a[i]->is_todo() == b[i]->is_todo(),
               "The status of actor %zu differs between the computed and fused states #%lu (enabled/done/todo: %d%d%d "
               "computed, %d%d%d fused)",
               i, num, b[i]->is_enabled(), b[i]->is_done(), b[i]->is_todo(), a[i]->is_enabled(), a[i]->is_done(),
               a[i]->is_todo());
  }
}

WutState* WutState::split_at(size_t k)
{
  xbt_assert(k < internal_transitions_.size());
  XBT_DEBUG("Splitting the macro-state #%lu at position %zu (state #%lu)", get_num(), k, internal_nums_[k]);
  auto lower_top_sleep_set = sleep_set_at(k + 1);
  StatePtr upper(new WutState(SplitTag{}, *this, k), true);
  if (_sg_mc_debug)
    check_against_fused(*static_cast<WutState*>(upper.get()), upper->get_num(), fused_states_);
  move_front_to(upper, k);
  top_sleep_set_ = internal_transitions_.empty() ? nullptr : std::move(lower_top_sleep_set);
  return static_cast<WutState*>(upper.get()); // Owned by its parent
}

std::unordered_set<Aid> WutState::get_sleeping_actors_at(size_t k, Aid after_actor) const
{
  if (k == internal_transitions_.size())
    return get_sleeping_actors(after_actor);
  // The opened transitions of an internal state are its internal transition, of after_actor: none is before it
  std::unordered_set<Aid> actors;
  for (const auto& [aid, _] : *sleep_set_at(k))
    actors.insert(aid);
  if (_sg_mc_debug)
    if (auto it = fused_states_.find(internal_nums_[k]); it != fused_states_.end())
      xbt_assert(static_cast<const WutState*>(it->second.get())->get_sleeping_actors(after_actor) == actors,
                 "The sleeping actors computed for state #%lu differ from those of the fused state", internal_nums_[k]);
  return actors;
}

std::unordered_set<Aid> WutState::get_sleeping_actors(Aid after_actor) const
{
  std::unordered_set<Aid> actors;
  for (const auto& [aid, _] : get_sleep_set()) {
    xbt_assert(aid.c_val() != 0);
    actors.insert(aid);
  }
  // Access them directly to ensure the order of traversal
  std::lock_guard lock(opened_mutex_);
  for (const auto& t : opened_) {
    if (t->aid_ == after_actor)
      break;
    xbt_assert(t->aid_.c_val() != 0);

    actors.insert(t->aid_);
  }
  return actors;
}

void WutState::on_branch_completion()
{
  State::on_branch_completion();

  if (_sg_mc_explore_algo == "parallel") {

    // Let's mark that this state is not owned by the explorers anymore
    WutState* curr_state = this;

    while (not curr_state->owned_by_the_explorers_) {
      curr_state = static_cast<WutState*>(curr_state->get_parent_state());
      xbt_assert(
          curr_state != nullptr,
          "This state was previously owned by the explorers, why isn't that information marked somewhere? Fix Me");
    }

    curr_state->owned_by_the_explorers_ = false;

    if (not curr_state->to_be_inserted_.empty()) {
      state_with_remaining_work.erase(curr_state->get_num());
    }

    std::vector<StatePtr> inserted_states = {};
    while (not curr_state->to_be_inserted_.empty()) {
      auto seq = std::move(curr_state->to_be_inserted_.back());
      curr_state->to_be_inserted_.pop_back();
      auto new_state = curr_state->insert_into_tree(seq, Exploration::get_instance()->get_remote_app());
      if (new_state)
        inserted_states.push_back(new_state);
    }

    // If we are running in parallel, we have to warn the TreeHandler about those new things to explore
    //   another solution for that would be to change the return type of that method, but since it's inherited from
    //   basic State, I am not sure of what is easier to read
    if (not inserted_states.empty())
      throw StatesToVisit(inserted_states);
  }
}

} // namespace simgrid::mc
