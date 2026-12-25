/* Copyright (c) 2015-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_TRANSITION_HPP
#define SIMGRID_MC_TRANSITION_HPP

#include "simgrid/forward.h" // aid_t
#include "src/mc/mc_forward.hpp"
#include "src/mc/smemory/MemoryAccessTrace.hpp"
#include "xbt/utility.hpp"   // XBT_DECLARE_ENUM_CLASS

#include <atomic>
#include <boost/smart_ptr/intrusive_ref_counter.hpp>
#include <cstdint>
#include <memory>
#include <string>

namespace simgrid::mc {

using EventHandle = uint32_t;

/** An element in the recorded path
 *
 *  At each decision point, we need to record which process transition
 *  is triggered and potentially which value is associated with this
 *  transition. The value is used to find which communication is triggered
 *  in things like waitany and for associating a given value of MC_random()
 *  calls.
 */
class Transition {
  // Support for the TransitionPtr datatype, aka boost::intrusive_ptr<Transition>
  std::atomic_uint_fast16_t refcount_{0};
  friend void intrusive_ptr_add_ref(Transition* transition)
  {
    transition->refcount_.fetch_add(1, std::memory_order_relaxed);
  }
  friend void intrusive_ptr_release(Transition* transition)
  {
    if (transition->refcount_.fetch_sub(1, std::memory_order_acq_rel) == 1)
      delete transition;
  }

  /* Global statistics */
  static std::atomic_ulong executed_transitions_;

  friend State; // FIXME remove this once we have a proper class to handle the statistics

public:
  static std::atomic_ulong replayed_transitions_;

  /* Ordering is important here. depends() implementations only consider subsequent types in this ordering */
  XBT_DECLARE_ENUM_CLASS(
      Type,
      /* First because indep with anybody including themselves */
      RANDOM, ACTOR_JOIN, ACTOR_SLEEP,
      /* high priority because indep with everybody but the local actions of the child */
      ACTOR_CREATE, ACTOR_EXIT, /* EXIT must be after JOIN and CREATE */
      /* high priority because they can rewrite themselves to *_WAIT */
      TESTANY, WAITANY,
      /* BARRIER transitions sorted alphabetically */
      BARRIER_ASYNC_LOCK, BARRIER_WAIT,
      /* Alphabetical ordering of COMM_* */
      COMM_ASYNC_RECV, COMM_ASYNC_SEND, COMM_IPROBE, COMM_PROBE, COMM_TEST, COMM_WAIT,
      /* alphabetical, but the MUTEX_LOCK_NOMC that is not used in MC mode and thus only used for debug msg */
      MUTEX_ASYNC_LOCK, MUTEX_TEST, MUTEX_TRYLOCK, MUTEX_UNLOCK, MUTEX_WAIT, MUTEX_LOCK_NOMC,
      /* alphabetical ordering of SEM transitions */
      SEM_ASYNC_LOCK, SEM_UNLOCK, SEM_WAIT, SEM_LOCK_NOMC,
      /* alphabetical ordering of condition variable transitions */
      CONDVAR_ASYNC_LOCK, CONDVAR_BROADCAST, CONDVAR_SIGNAL, CONDVAR_WAIT, CONDVAR_NOMC,
      /* atomic operations of the application, instrumented by smemory */
      ATOMIC,
      /* UNKNOWN must be last */
      UNKNOWN);
  Type type_ = Type::UNKNOWN;

  Aid aid_ = mc::Aid::INVALID;

  /** The user function call that caused this transition to exist. Format: >>filename:line:function()<< */
  std::unique_ptr<std::string> call_location_;

private:
  static const std::string empty_string; // Trick to return an empty string when no call_location was provided
  std::unique_ptr<smemory::MemoryAccessTrace> memory_trace_ = nullptr;

public:
  smemory::MemoryAccessTrace& get_memory_trace()
  {
    if (memory_trace_ == nullptr)
      memory_trace_ = std::make_unique<smemory::MemoryAccessTrace>();
    return *memory_trace_;
  }
  /** The memory accesses done by the actor since its previous transition, or nullptr if there is none */
  const smemory::MemoryAccessTrace* get_memory_trace_or_null() const
  {
    return memory_trace_ == nullptr || memory_trace_->empty() ? nullptr : memory_trace_.get();
  }

  /* Which transition was executed for this simcall
   *
   * Some simcalls can lead to different transitions:
   *
   * * waitany/testany can trigger on different messages;
   *
   * * random can produce different values.
   */
  unsigned short times_considered_ = 0;

  Transition() = default;
  Transition(Type type, Aid issuer, int times_considered)
      : type_(type), aid_(issuer), times_considered_(static_cast<unsigned short>(times_considered))
  {
  }
  virtual ~Transition();

  /** Returns a textual representation of the transition. Pointer adresses are omitted if verbose=false */
  virtual std::string to_string(bool verbose = false) const;
  /** Returns something like >>label = "desc", color = c<< to describe the transition in dot format */
  virtual std::string dot_string() const;

  std::string const& get_call_location() const
  {
    return call_location_ == nullptr ? empty_string : *call_location_.get();
  }

  /* Moves the application toward a path that was already explored, but don't change the current transition */
  void replay(RemoteApp& app) const;

  /* We ensure that all functions are properly inlined within dispatch_depends that does the real job.
   * The virtual function still exists for the tests that define some mock transition types, of type_ UNKNOWN
   *
   * This type UNKNWON and the virtual function is also used by CriticalTransition, which needs it to be
   * universally independent. Introducing an AlwaysIndep transition for CriticalTransition would be cleaner,
   * but I guess it's OK as is.
   */
  virtual bool depends(const Transition* other) const { return false; }

  bool dispatch_depends(const Transition* other) const;

  /* Transitions can be co-enabled if there can exist a state in which one actor wants to do one of them
     and an other actor wants to do the other one */
  virtual bool can_be_co_enabled(const Transition* other) const
  {
    if (other->type_ < type_)
      return other->can_be_co_enabled(this);
    else
      return other->aid_ != aid_;
  }

  /**
   The reversible race detector should only be used if we already have the assumption
   this <* other (see Source set: a foundation for ODPOR). In particular this means that :
   - this -->_E other
   - proc(this) != proc(other)
   - there is no event e s.t. this --> e --> other

    @note: It is safe to assume that there is indeed a race between the two events in the execution;
     indeed, the question the method answers is only sensible in the context of a race

     @note: Be carefull when implementing new transition, this method is NOT symmetrical (meaning that
     this.reversible_race(other) may be different from other.reversible_race(this)). Be sure to implement
     both way or the reduction might fail.

     @note: parameters exec, this_handle and other_handle are only used for some semaphore and condvar for now.
     In particular, there contains the sequence in which the transitions are found, as well as the id of the
     transitions in that sequence.
  */
  virtual bool reversible_race(const Transition* other, const odpor::Execution* exec, EventHandle this_handle,
                               EventHandle other_handle) const
  {
    xbt_die("%s unimplemented for %s", __func__, to_c_str(type_));
  }

  /* Returns the total amount of transitions executed so far (for statistics) */
  static unsigned long get_executed_transitions() { return executed_transitions_; }
  /* Returns the total amount of transitions replayed so far while backtracing (for statistics) */
  static unsigned long get_replayed_transitions() { return replayed_transitions_; }

  void deserialize_memory_tracker(mc::Channel& channel);
};

/** Make a new transition from serialized description */
Transition* deserialize_transition(Aid issuer, int times_considered, mc::Channel& channel);

} // namespace simgrid::mc

#endif
