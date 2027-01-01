/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_KERNEL_ACTOR_SPINDETECTOR_HPP
#define SIMGRID_KERNEL_ACTOR_SPINDETECTOR_HPP

#include "simgrid/forward.h"
#include "xbt/base.h"

#include <cstdint>
#include <limits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace simgrid::kernel::actor {

/** Turns the spin loops on a mutex trylock into a wait for that mutex (model-check/spin-trylock).
 *
 * An actor spins when it retries a trylock that failed, in a loop that changes nothing: under a scheduler that always
 * picks it (as PCT does when the owner of the mutex has a lower priority), the trace never ends, and the exhaustive
 * exploration tree is infinite. The detector runs in the application and watches each actor between two failed trylocks
 * of the same mutex (the anchors). The actor is in the same state at both anchors, and its next iteration is a copy of
 * the previous one, if in between:
 *  - it only did mutex operations (any other simcall, allocation or free counts as an effect);
 *  - each location that it wrote holds the value that it had at the first anchor;
 *  - it took no mutex last released by another actor, which could make it see what that actor did.
 * It is then made to lock the mutex of the anchors, at the point of its next iteration where it holds the fewest
 * mutexes (so as not to hold the ones that the owner may need). It thus waits for the mutex with transitions that the
 * reduction already knows, instead of retrying. If it takes no other mutex between that point and its trylock, it keeps
 * the mutex, and its trylock succeeds without a transition. Otherwise, it unlocks the mutex right away and retries: it
 * may not hold the mutex while taking the others in another order than the actors that hold them. Sleeping does not
 * count as an effect, as the time does not pass under the model checker.
 *
 * Keeping the mutex matters when several actors spin on it: a lock and unlock without anything in between can make the
 * trylock of another spinning actor fail, which then waits the same way, and so on forever, which the program cannot
 * do (it only holds the mutex when its trylock succeeds, and then makes progress).
 *
 * This assumes that the loop only waits for that mutex: a loop that also stops on a flag set by another actor under
 * another mutex would wait for the mutex instead. The locals kept in registers are not observed either: a loop bounded
 * by such a counter looks like a spin loop, and its last iteration is not explored. */
class XBT_PUBLIC SpinDetector {
  static bool enabled_;
  static std::unordered_map<unsigned, aid_t> last_unlockers_; // The actor that last unlocked each mutex, by mutex id

  activity::MutexImpl* anchor_ = nullptr;         // The mutex of the last failed trylock
  bool clean_                  = false;           // Whether the actor did nothing with an effect since the anchor
  std::unordered_set<activity::MutexImpl*> used_; // The mutexes that the actor used since the anchor
  std::unordered_set<activity::MutexImpl*> previous_used_; // The ones that it used between the two previous anchors
  std::unordered_map<uintptr_t, std::vector<unsigned char>> written_; // Values before the writes since the anchor
  size_t fewest_held_ = std::numeric_limits<size_t>::max(); // The fewest mutexes held at a simcall since the anchor
  bool took_since_fewest_ = false; // Whether the actor took a mutex since the first simcall where it held the fewest
  bool taking_            = false; // Whether its last simcall takes a mutex (counted at the next one, if any)

  activity::MutexImpl* to_wait_     = nullptr; // The mutex to wait for, once the actor holds no more than wait_held_
  size_t wait_held_                 = 0;
  bool keep_                        = false;   // Whether the actor keeps to_wait_ until its trylock, once locked
  activity::MutexImpl* kept_        = nullptr; // The mutex that the actor keeps for its next trylock, if any
  activity::MutexImpl* waiting_for_ = nullptr; // The mutex that the actor is locking and unlocking, if any
  static bool told_;                           // Whether the application already said that an actor spins

  size_t count_held(const ActorImpl* self) const;
  void on_acquisition(const ActorImpl* self, activity::MutexImpl* mutex);
  void restart(activity::MutexImpl* anchor);

public:
  static bool is_enabled() { return enabled_; }
  /** The mutex that the actor waits for instead of spinning on it, or nullptr */
  activity::MutexImpl* get_waiting_for() const { return waiting_for_; }
  static void enable() { enabled_ = true; }

  /** Called when the simcall of an actor is executed, with its observer (or nullptr) */
  static void on_execute(ActorImpl* self, const SimcallObserver* observer);
  /** Called when the actor issues a simcall, with its observer (or nullptr) */
  void before_simcall(ActorImpl* self, const SimcallObserver* observer);
  /** Called before each trylock of the actor: true if it already holds the mutex for it, which then succeeds */
  bool take_kept(activity::MutexImpl* mutex);
  /** Called after each trylock of the actor */
  void on_trylock(const ActorImpl* self, activity::MutexImpl* mutex, bool success);
  /** Called before the actor writes this location */
  void on_write(uintptr_t where, size_t size);
  /** Called when the actor allocates or frees memory */
  void on_effect() { clean_ = false; }
};
} // namespace simgrid::kernel::actor

#endif
