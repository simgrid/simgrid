/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_SLEEPSETSTATE_HPP
#define SIMGRID_MC_SLEEPSETSTATE_HPP

#include "src/mc/api/RemoteApp.hpp"
#include "src/mc/api/states/State.hpp"
#include <format>
#include <memory>
#include <string>

namespace simgrid::mc {

class XBT_PUBLIC SleepSetState : public State {
public:
  /* Sleep sets are composed of the actor and the corresponding transition that made it being added to the sleep
   * set. With this information, it is check whether it should be removed from it or not when exploring a new
   * transition */
  using SleepSet = std::map<Aid, TransitionPtr>;

protected:
  /* Never modified once built, so that a state shares the sleep set of its parent when they are equal, which is the
   * usual case: no copy of the map nor of its transitions. */
  const std::shared_ptr<const SleepSet> sleep_set_;
  /* For a macro-state: the sleep set of its top. Those of the internal states are computed from it (sleep_set_at) */
  std::shared_ptr<const SleepSet> top_sleep_set_;

  SleepSetState(SplitTag tag, const SleepSetState& macro, size_t k);

private:
  void mark_sleeping_actors_done();
  static std::shared_ptr<const SleepSet> child_sleep_set(const SleepSetState& parent,
                                                         const TransitionPtr& incoming_transition);

public:
  explicit SleepSetState(const RemoteApp& remote_app);
  explicit SleepSetState(const RemoteApp& remote_app, const StatePtr& parent_state,
                         const TransitionPtr& incoming_transition, bool set_actor_status = true);

  void add_arbitrary_transition(RemoteApp& remote_app);
  /** Whether the application may pick the transitions by itself from this state */
  bool can_go_one_way() const;
  virtual std::unordered_set<Aid> get_sleeping_actors(Aid) const;
  std::vector<Aid> get_enabled_minus_sleep() const;

  SleepSet const& get_sleep_set() const { return *sleep_set_; }
  /** The sleep set of the internal state at position k of this macro-state (its own one for k = its number of internal
   *  transitions): the sleep set of the top, without the transitions that depend on the internal ones before k */
  std::shared_ptr<const SleepSet> sleep_set_at(size_t k) const;
  bool is_actor_sleeping(Aid actor) const;

  std::string string_of_sleep_set() const
  {
    if (sleep_set_->empty())
      return "[]";
    else
      return std::format("[{}]", std::accumulate(std::next(sleep_set_->begin()), sleep_set_->end(),
                                                 std::format("<{},{}", sleep_set_->begin()->first.c_val(),
                                                             sleep_set_->begin()->second->to_string()),
                                                 [](std::string a, auto b) {
                                                   return std::format("{};<{},{}", a, b.first.c_val(),
                                                                      b.second->to_string());
                                                 }));
  }
};

} // namespace simgrid::mc

#endif
