/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_WUTSTATE_HPP
#define SIMGRID_MC_WUTSTATE_HPP

#include "src/mc/api/RemoteApp.hpp"
#include "src/mc/api/states/SleepSetState.hpp"
#include "src/mc/explo/odpor/WakeupTree.hpp"
#include "src/mc/explo/odpor/odpor_forward.hpp"
#include "src/mc/mc_forward.hpp"
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace simgrid::mc {

struct StatesToVisit : public std::exception {
  std::vector<StatePtr> to_visit;
  explicit StatesToVisit(const std::vector<StatePtr>& to_visit) : to_visit(to_visit) {}
};

class XBT_PRIVATE WutState : public SleepSetState {

  // A vector containing the sequence that couldn't be inserted for now
  //   this is used in parallel execution when this state is not owned by the Tree Handler
  std::vector<odpor::PartialExecution> to_be_inserted_;

  bool owned_by_the_explorers_ = false;

  WutState(SplitTag tag, const WutState& macro, size_t k) : SleepSetState(tag, macro, k) {}

  // With model-check/debug, the states fused into macro-states are kept here, to check the states computed from them
  static std::unordered_map<unsigned long, StatePtr> fused_states_;

public:
  explicit WutState(RemoteApp& remote_app) : SleepSetState(remote_app) {}
  explicit WutState(RemoteApp& remote_app, const StatePtr& parent_state, const TransitionPtr& incoming_transition,
                    bool set_actor_status = true)
      : SleepSetState(remote_app, parent_state, incoming_transition, set_actor_status)
  {
  }
  ~WutState();

  /**
   * @brief Add the states needed to explore the sequence w from this state, if the tree does not cover it already
   *
   * w is modified during the insertion. Returns the last state of the added sequence, or nullptr if nothing was added
   * (possibly because the insertion is postponed until the end of an ongoing exploration).
   */
  StatePtr insert_into_tree(odpor::PartialExecution& w, RemoteApp& remote_app, size_t distance = 0);

  /** Fuses the chain of states, from the top, into its bottom (see State::internal_transitions_) */
  static void fuse(std::vector<WutState*> const& chain, WutState& bottom);
  /** Builds the internal state at position k of this macro-state as a full state, between the positions before k and
   *  this state, which keeps the positions after k. Returns the new state. */
  WutState* split_at(size_t k);
  /** The sleeping actors of the internal state at position k (see get_sleeping_actors) */
  std::unordered_set<Aid> get_sleeping_actors_at(size_t k, Aid after_actor) const;

  unsigned int direct_children() const { return static_cast<unsigned int>(opened_.size() - closed_.size()); }

  // Besides the opened children, an actor may still have variants to execute (e.g., the other communications of a
  // WaitAny), that are only opened when explored.
  bool has_more_to_be_explored() const override
  {
    return direct_children() > 0 || SleepSetState::has_more_to_be_explored();
  }

  std::unordered_set<Aid> get_sleeping_actors(Aid after_actor) const override;

  void give_ownership_to_explorers() { owned_by_the_explorers_ = true; }

  void on_branch_completion() override;

  static std::set<unsigned long> state_with_remaining_work;
};

} // namespace simgrid::mc

#endif
