/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_ODPOR_HPP
#define SIMGRID_MC_ODPOR_HPP

#include "simgrid/forward.h"
#include "src/mc/explo/odpor/Execution.hpp"
#include "src/mc/explo/odpor/odpor_forward.hpp"
#include "src/mc/explo/reduction/Reduction.hpp"

namespace simgrid::mc {

class ODPOR : public Reduction {

public:
  ODPOR()           = default;
  ~ODPOR() override = default;

  class RaceUpdate : public Reduction::RaceUpdate {
  public:
    /* Where to insert a sequence: in a macro-state, the position is given by its distance to the bottom (0 for a plain
     * state), which does not change when the macro-state is split (see WutState::insert_into_tree) */
    struct Insertion {
      StatePtr state;
      size_t distance;
      odpor::PartialExecution sequence;
    };

  private:
    std::vector<Insertion> insertions_;

  public:
    RaceUpdate() = default;
    void add_element(StatePtr state, size_t distance, odpor::PartialExecution v)
    {
      insertions_.emplace_back(std::move(state), distance, std::move(v));
    }
    std::vector<Insertion>& get_value() { return insertions_; }
  };
  Reduction::RaceUpdate* empty_race_update() override { return new RaceUpdate(); }
  void delete_race_update(Reduction::RaceUpdate* race_update) override { delete (RaceUpdate*)race_update; }
  Reduction::RaceUpdate* races_computation(odpor::Execution& E, stack_t* S,
                                           std::vector<StatePtr>* opened_states) override;
  unsigned long apply_race_update(RemoteApp& remote_app, Reduction::RaceUpdate* updates,
                                  std::vector<StatePtr>* opened_states = nullptr) override;
  Aid next_to_explore(odpor::Execution& E, stack_t* S) override;
  /** Fuses the chains of atomics of one actor into macro-states (see the head of State.cpp) */
  void compact(stack_t& stack, size_t first, Reduction::RaceUpdate* updates) override;
  StatePtr state_create(RemoteApp& remote_app, StatePtr parent_state, TransitionPtr incoming_transition) override;
  void on_backtrack(State* s) override;
  void consider_best(StatePtr state) override;

  ReductionMode get_kind() const override { return ReductionMode::odpor; }
};

} // namespace simgrid::mc

#endif
