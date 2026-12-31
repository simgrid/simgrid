/* Copyright (c) 2015-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_TRANSITION_SYNCHRO_HPP
#define SIMGRID_MC_TRANSITION_SYNCHRO_HPP

#include "src/mc/explo/odpor/Execution.hpp"
#include "src/mc/remote/Channel.hpp"
#include "src/mc/smemory/runtime/smemory_observer.h"
#include "src/mc/transition/Transition.hpp"

#include <cstdint>
#include <stdexcept>

namespace simgrid::mc {

class BarrierTransition final : public Transition {
  unsigned bar_;
  unsigned round_; // Round of the barrier that this transition takes part in

public:
  std::string to_string(bool verbose) const override;
  BarrierTransition(Aid issuer, int times_considered, Type type, mc::Channel& channel);
  bool depends(const Transition* o) const override
  {
    using enum Type;
    if (o->type_ != BARRIER_ASYNC_LOCK && o->type_ != BARRIER_WAIT)
      return false; // barriers are INDEP with non-barrier transitions

    const auto* other = static_cast<const BarrierTransition*>(o);
    if (bar_ != other->bar_)
      return false;

    // LOCK indep LOCK: requests are not ordered in a barrier
    if (type_ == BARRIER_ASYNC_LOCK && other->type_ == BARRIER_ASYNC_LOCK)
      return false;

    // WAIT indep WAIT: requests are not ordered
    if (type_ == BARRIER_WAIT && other->type_ == BARRIER_WAIT)
      return false;

    // LOCK/WAIT is dependent because lock may enable wait, which only holds within the same round
    return round_ == other->round_;
  }
  bool reversible_race(const Transition* other, const odpor::Execution* exec, EventHandle this_handle,
                       EventHandle other_handle) const override;
};

class CondvarTransition final : public Transition {
  unsigned int condvar_;
  unsigned int mutex_;
  bool granted_;
  bool timeout_;

public:
  std::string to_string(bool verbose) const override;
  CondvarTransition(Aid issuer, int times_considered, Type type, mc::Channel& channel);
  bool can_be_co_enabled(const Transition* other) const override;
  bool reversible_race(const Transition* other, const odpor::Execution* exec, EventHandle this_handle,
                       EventHandle other_handle) const override;

  unsigned int get_condvar() const { return this->condvar_; }
  unsigned int get_mutex() const { return this->mutex_; }
  bool is_granted() const { return this->granted_; }
};

class MutexTransition final : public Transition {
  uintptr_t mutex_;
  Aid owner_;

public:
  std::string to_string(bool verbose) const override;
  MutexTransition(Aid issuer, int times_considered, Type type, mc::Channel& channel);
  bool can_be_co_enabled(const Transition* other) const override;
  bool reversible_race(const Transition* other, const odpor::Execution* exec, EventHandle this_handle,
                       EventHandle other_handle) const override;

  uintptr_t get_mutex() const { return this->mutex_; }
  Aid get_owner() const { return this->owner_; }
};

class SemaphoreTransition final : public Transition {
  unsigned int sem_; // ID
  bool granted_;
  int capacity_;

public:
  std::string to_string(bool verbose) const override;
  SemaphoreTransition(Aid issuer, int times_considered, Type type, mc::Channel& channel);
  bool reversible_race(const Transition* other, const odpor::Execution* exec, EventHandle this_handle,
                       EventHandle other_handle) const override;

  int get_capacity() const { return capacity_; }
  unsigned int get_sem() const { return sem_; }
};

/** An atomic operation of the application, done by its actor right after this transition */
class AtomicTransition final : public Transition {
  smemory::Location location_;
  uint64_t size_;
  smemory::AtomicKind kind_;
  smemory::AtomicOrder order_;

public:
  AtomicTransition(Aid issuer, int times_considered, mc::Channel& channel);
  std::string to_string(bool verbose) const override;
  bool reversible_race(const Transition* other, const odpor::Execution* exec, EventHandle this_handle,
                       EventHandle other_handle) const override;

  const smemory::Location& get_location() const { return location_; }
  /** Whether this operation writes the location (a store or a read-modify-write) */
  bool is_write() const { return kind_ != smemory::AtomicKind::LOAD; }
  /** Whether this operation can acquire: a load or a read-modify-write, ordered acquire or stronger */
  bool is_acquire() const
  {
    return kind_ != smemory::AtomicKind::STORE &&
           (order_ == smemory::AtomicOrder::ACQUIRE || order_ == smemory::AtomicOrder::ACQ_REL ||
            order_ == smemory::AtomicOrder::SEQ_CST);
  }
  /** Whether this operation can release: a store or a read-modify-write, ordered release or stronger */
  bool is_release() const
  {
    return is_write() && (order_ == smemory::AtomicOrder::RELEASE || order_ == smemory::AtomicOrder::ACQ_REL ||
                          order_ == smemory::AtomicOrder::SEQ_CST);
  }
  /** Whether this operation is a read-modify-write, which continues the release sequences */
  bool is_rmw() const { return kind_ == smemory::AtomicKind::RMW; }
  /** Whether both operations touch a common byte and one of them writes it */
  bool conflicts_with(const AtomicTransition& other) const
  {
    return (kind_ != smemory::AtomicKind::LOAD || other.kind_ != smemory::AtomicKind::LOAD) &&
           location_.actor == other.location_.actor && location_.block == other.location_.block &&
           location_.offset < other.location_.offset + other.size_ && other.location_.offset < location_.offset + size_;
  }
};

} // namespace simgrid::mc

#endif
