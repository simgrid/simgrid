/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_STRATLOCALINFO_HPP
#define SIMGRID_MC_STRATLOCALINFO_HPP

#include "simgrid/forward.h"
#include "src/mc/api/states/State.hpp"
#include "src/mc/remote/mc_protocol.h"

#include <map>
#include <utility>
#include <vector>

namespace simgrid::mc {

/* Probabilistic Concurrency Testing (Burckhardt et al., ASPLOS 2010), used by the pct strategy. Each actor gets a
 * random priority, all of them at least pct-depth, and the enabled actor with the highest priority runs. pct-depth - 1
 * change points are drawn among the first pct-steps transitions: the actor that executes the i-th one then gets the
 * priority i, lower than all the initial ones. A bug that needs d ordering constraints is then found by a single trace
 * with probability at least 1/(n * k^(d-1)), for n actors and k steps.
 * The priorities only depend on the seed and on the path from the root: each state stores the actors whose priority
 * dropped on its path (see State::pct_lowered_), so that any state, replayed or split, makes the same choice.
 *
 * With a negative pct-steps -p, the strategy is instead the simple variant of POS (Yuan et al., CAV 2018): before each
 * step, all the priorities are drawn again with probability 1/p, and pct-depth is unused. The full POS also redraws
 * the priorities of the events that race with the executed one, which the application cannot know when it goes one
 * way. The priorities of a state then only depend on the seed and on its depth: on the last depth where they were
 * drawn again. */
namespace pct {
using Lowered = std::vector<std::pair<Aid, unsigned>>;
/** The seed, the depth of the targeted bugs and the number of steps: the configuration in the checker, and the values
 *  sent by the checker in the application when it chooses the transitions by itself (one way) */
struct Params {
  unsigned long seed;
  unsigned long bug_depth;
  long steps; // Negative for the simple variant of POS
};
Params params_from_config();
/** The priority of the actor in a state of the given depth, whose actors with a dropped priority are given */
unsigned long priority(Aid aid, const Lowered& lowered, const Params& params, unsigned long depth);
/** Updates the actors with a dropped priority after the transition of that actor that leads to the given depth */
void lower(Lowered& lowered, unsigned long depth, Aid aid, const Params& params);
/** What the application needs to go one way from the given state */
s_mc_pct_t one_way_start(const State& state);
} // namespace pct

class ExplorationStrategy {

public:
  ExplorationStrategy();

  /** Returns the best transition among according to the StratLocalInfo for this state.
   *  The StratLocalInfo should consider only enabled transition not already done.
   *  Furthermore, if must_be_todo is set to true, only transitions marked as todo
   *  should be considered. */
  std::pair<Aid, int> best_transition_in(const State* state, bool must_be_todo) const;

  /** Returns the best transition among those that should be interleaved. */
  std::pair<Aid, int> next_transition_in(const State* state) const { return best_transition_in(state, true); }

  /** Return the associated value of the actor */
  int get_actor_valuation_in(const State* state, Aid aid) const;

  /** Ensure at least one transition is marked as todo among the enabled ones not done.
   *  If required, it marks as todo the best transition according to the StratLocalInfo. */
  void consider_best_in(State* state) const
  {
    if (auto actors = state->get_actors_list();
        std::ranges::any_of(actors, [](const auto& actor) { return actor.has_value() and actor->is_todo(); }))
      return;
    Aid best_aid = best_transition_in(state, false).first;
    if (best_aid.has_value())
      state->consider_one(best_aid);
  }

  /** Ensure at least one transition is marked as todo among the enabled ones not done in E.
   *  If required, it marks as todo the best transition according to the StratLocalInfo. */
  Aid consider_best_among_set_in(State* state, std::unordered_set<Aid> E) const;

  /** After the call to this function, at least one transition from set of process E will
   *  be explored at some point, ie. one transition must be marked todo, already been marked
   *  todo, or already been done */
  Aid ensure_one_considered_among_set_in(State* state, const std::unordered_set<Aid>& E) const;
};

} // namespace simgrid::mc

#endif
