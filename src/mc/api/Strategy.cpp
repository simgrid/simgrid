/* Copyright (c) 2016-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/api/Strategy.hpp"
#include "simgrid/forward.h"
#include "src/mc/mc_config.hpp"
#include "xbt/log.h"
#include "xbt/random.hpp"

#include <algorithm>
#include <utility>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_strategy, mc, "Generic exploration algorithm of the model-checker");

namespace simgrid::mc {

namespace pct {
// The random values of PCT do not use the generator of xbt::random, so that they only depend on the seed
static unsigned long splitmix64(unsigned long x)
{
  x += 0x9e3779b97f4a7c15UL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9UL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebUL;
  return x ^ (x >> 31);
}

Params params_from_config()
{
  return Params{static_cast<unsigned long>(_sg_mc_random_seed.get()),
                static_cast<unsigned long>(_sg_mc_pct_depth.get()), static_cast<long>(_sg_mc_pct_steps.get())};
}

unsigned long priority(Aid aid, const Lowered& lowered, const Params& params, unsigned long depth)
{
  if (params.steps < 0) { // POS: the priorities drawn at the last depth where they were drawn again (0 at least)
    const auto period   = static_cast<unsigned long>(-params.steps);
    unsigned long drawn = depth;
    while (drawn > 0 && splitmix64(splitmix64(params.seed + 2) ^ drawn) % period != 0)
      drawn--;
    return splitmix64(splitmix64(params.seed ^ splitmix64(drawn)) ^ aid.value());
  }
  if (auto it = std::ranges::find(lowered, aid, &Lowered::value_type::first); it != lowered.end())
    return it->second;
  // Distinct with a high probability, and all above the dropped priorities
  return params.bug_depth + (splitmix64(splitmix64(params.seed) ^ aid.value()) >> 1);
}

void lower(Lowered& lowered, unsigned long depth, Aid aid, const Params& params)
{
  if (params.steps < 0) // POS changes no priority on its own
    return;
  // The i-th change point, drawn between 1 and steps (a few computations, cheaper to redo than to store)
  for (unsigned long i = 1; i < params.bug_depth; i++)
    if (1 + splitmix64(splitmix64(params.seed + 1) + i) % static_cast<unsigned long>(params.steps) == depth) {
      std::erase_if(lowered, [aid](auto const& entry) { return entry.first == aid; });
      lowered.emplace_back(aid, static_cast<unsigned>(i));
      return;
    }
}

s_mc_pct_t one_way_start(const State& state)
{
  auto params = params_from_config();
  s_mc_pct_t res{};
  res.seed            = params.seed;
  res.bug_depth       = params.bug_depth;
  res.steps           = params.steps;
  res.state_depth     = state.get_depth();
  auto const& lowered = state.get_pct_lowered();
  xbt_assert(lowered.size() <= MC_PCT_MAX_LOWERED); // There is one entry at most per change point
  res.lowered_count = static_cast<uint32_t>(lowered.size());
  for (size_t i = 0; i < lowered.size(); i++) {
    res.lowered_aid[i]      = lowered[i].first.value();
    res.lowered_priority[i] = lowered[i].second;
  }
  return res;
}

// The actor with the highest priority among the given ones, or Aid::INVALID if there is none
template <typename Range> static Aid best_of(const State* state, Range const& aids)
{
  Aid best;
  unsigned long best_priority = 0;
  auto params                 = params_from_config();
  for (Aid aid : aids) {
    auto prio = priority(aid, state->get_pct_lowered(), params, state->get_depth());
    if (not best.has_value() or prio > best_priority or (prio == best_priority and aid.value() < best.value())) {
      best          = aid;
      best_priority = prio;
    }
  }
  return best;
}
} // namespace pct

ExplorationStrategy::ExplorationStrategy() = default;

std::pair<Aid, int> ExplorationStrategy::best_transition_in(const State* state, bool must_be_todo) const
{
  // If the state has not been initialized with the actor states
  if (not state->has_been_initialized()) {
    const auto& opened_transitions = state->get_opened_transitions();
    // Those are states created by the reduction that HAVE to be explored, but
    // do not yet contain informations about the application, so impossible to
    // add any form of TODO
    if (opened_transitions.empty())
      return std::make_pair(0u, state->get_depth()); // we return an arbitrary actor != INVALID_AID
    if (_sg_mc_strategy == "none") {
      return std::make_pair(opened_transitions[0]->aid_, state->get_depth());
    } else if (_sg_mc_strategy == "pct") {
      std::vector<Aid> aids;
      for (auto const& t : opened_transitions)
        aids.push_back(t->aid_);
      return std::make_pair(pct::best_of(state, aids), state->get_depth());
    } else {
      int chosen = xbt::random::uniform_int(0, static_cast<int>(opened_transitions.size() - 1));
      return std::make_pair(opened_transitions[chosen]->aid_, 0);
    }
  }

  // For now, we only have two way of considering local actors
  //   + either arbitrary in inserted ordre
  //   + uniform over the activated
  auto actors = state->get_actors_list();

  if (_sg_mc_strategy == "none") {
    // The initial case
    if (state->get_opened_transitions().empty() and not must_be_todo) {
      auto actor_opt = std::ranges::find_if(actors, [](auto& actor) {
        return actor.has_value() and actor->is_enabled() and not actor->is_done();
      });
      if (actor_opt == actors.end())
        return std::make_pair(Aid::INVALID, state->get_depth());
      return std::make_pair(actor_opt->value().get_aid(), state->get_depth());
    }

    for (auto const& t : state->get_opened_transitions()) {
      /* Only consider actors (1) marked as interleaving by the checker and (2) currently enabled in the application */
      if (actors.size() <= t->aid_.value() or not actors[t->aid_.value()].has_value())
        continue;

      auto const actor = actors[t->aid_.value()].value();
      Aid aid          = actor.get_aid();
      if ((not actor.is_todo() && must_be_todo) || not actor.is_enabled() || actor.is_done()) {
        continue;
        XBT_DEBUG("Actor %d discarded as best possible transition", aid.c_val());
      }
      XBT_DEBUG("Actor %d is the best possible transition at state @ %lu", aid.c_val(), state->get_num());
      return std::make_pair(aid, state->get_depth());
    }
    return std::make_pair(Aid::INVALID, state->get_depth());
  } else if (_sg_mc_strategy == "pct") {
    std::vector<Aid> aids;
    for (auto const& actor : actors)
      if (actor.has_value() && (actor->is_todo() || not must_be_todo) && not actor->is_done() && actor->is_enabled())
        aids.push_back(actor->get_aid());
    return std::make_pair(pct::best_of(state, aids), state->get_depth());
  } else {
    int possibilities = 0;

    // Consider only valid actors
    for (auto const& actor : actors) {
      if (actor.has_value() && (actor.value().is_todo() || not must_be_todo) && (not actor.value().is_done()) &&
          actor.value().is_enabled())
        possibilities++;
    }

    int chosen;
    if (possibilities == 0)
      return std::make_pair(Aid::INVALID, 0);
    if (possibilities == 1)
      chosen = 0;
    else
      chosen = xbt::random::uniform_int(0, possibilities - 1);

    for (auto const& actor : actors) {
      if (not actor.has_value())
        continue;
      if (((not actor->is_todo()) && must_be_todo) || actor->is_done() || (not actor->is_enabled()))
        continue;
      if (chosen == 0) {
        return std::make_pair(actor->get_aid(), state->get_depth());
      }
      chosen--;
    }

    return std::make_pair(Aid::INVALID, 0);
  }
}

/** Return the associated value of the actor. For now it's not important, so we just return the depth. */
int ExplorationStrategy::get_actor_valuation_in(const State* state, Aid) const
{
  return static_cast<int>(state->get_depth());
}

/** Ensure at least one transition is marked as todo among the enabled ones not done in E.
 *  If required, it marks as todo the best transition according to the StratLocalInfo. */
Aid ExplorationStrategy::consider_best_among_set_in(State* state, std::unordered_set<Aid> E) const
{

  auto actors = state->get_actors_list();

  if (std::ranges::any_of(E, [&](const auto& aid) {
        return actors.size() > aid.value() && actors[aid.value()].has_value() && actors[aid.value()]->is_todo();
      }))
    return Aid::INVALID;
  if (_sg_mc_strategy == "none") {

    for (auto& actor : actors) {
      if (not actor.has_value())
        continue;
      Aid aid = actor->get_aid();
      if (E.contains(aid)) {
        xbt_assert(actor->is_enabled(), "Asked to consider one among a set containing the disabled actor %d",
                   aid.c_val());
        state->consider_one(aid);
        return aid;
      }
    }
  } else if (_sg_mc_strategy == "pct") {
    Aid aid = pct::best_of(state, E);
    xbt_assert(state->is_actor_enabled(aid), "Asked to consider one among a set containing the disabled actor %d",
               aid.c_val());
    state->consider_one(aid);
    return aid;
  } else {
    int chosen = xbt::random::uniform_int(0, static_cast<int>(E.size() - 1));
    for (Aid aid : E) {
      if (chosen > 0) {
        chosen--;
        continue;
      }
      xbt_assert(state->is_actor_enabled(aid), "Asked to consider one among a set containing the disabled actor %d",
                 chosen);
      state->consider_one(aid);
      return aid;
    }
  }
  return Aid::INVALID;
}

Aid ExplorationStrategy::ensure_one_considered_among_set_in(State* state, const std::unordered_set<Aid>& E) const
{
  for (auto& actor : state->get_actors_list()) {
    if (not actor.has_value())
      continue;
    // If we find an actor already satisfying condition E, we return
    if (E.contains(actor->get_aid()) && (actor->is_done() or actor->is_todo()))
      return Aid::INVALID;
  }

  return consider_best_among_set_in(state, E);
}
} // namespace simgrid::mc
