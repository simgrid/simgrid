/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/kernel/actor/SpinDetector.hpp"
#include "simgrid/s4u/Mutex.hpp"
#include "src/kernel/activity/MutexImpl.hpp"
#include "src/kernel/actor/ActorImpl.hpp"
#include "src/kernel/actor/SynchroObserver.hpp"
#include "xbt/log.h"

#include <algorithm>
#include <cstring>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(ker_spin, ker_actor, "Detection of the spin loops on a mutex trylock");

namespace simgrid::kernel::actor {

bool SpinDetector::enabled_ = false;
bool SpinDetector::told_    = false;
std::unordered_map<unsigned, aid_t> SpinDetector::last_unlockers_;

// The mutex that a simcall operates, or nullptr if it is not a mutex operation
static activity::MutexImpl* get_mutex(const SimcallObserver* observer)
{
  if (const auto* mutex_observer = dynamic_cast<const MutexObserver*>(observer))
    return mutex_observer->get_mutex();
  if (const auto* acquisition_observer = dynamic_cast<const MutexAcquisitionObserver*>(observer))
    return acquisition_observer->get_mutex();
  return nullptr;
}

size_t SpinDetector::count_held(const ActorImpl* self) const
{
  auto owned = [self](activity::MutexImpl* mutex) { return mutex->get_owner() == self; };
  return std::count_if(used_.begin(), used_.end(), owned) +
         std::count_if(previous_used_.begin(), previous_used_.end(), [this, &owned](activity::MutexImpl* mutex) {
           return not used_.contains(mutex) && owned(mutex);
         });
}

void SpinDetector::restart(activity::MutexImpl* anchor)
{
  anchor_        = anchor;
  clean_         = true;
  previous_used_ = std::move(used_);
  used_.clear();
  written_.clear();
  fewest_held_       = std::numeric_limits<size_t>::max();
  took_since_fewest_ = false;
  taking_            = false;
}

// Whether a simcall takes a mutex (or tries to)
static bool takes_mutex(const SimcallObserver* observer)
{
  const auto* mutex_observer = dynamic_cast<const MutexObserver*>(observer);
  return mutex_observer != nullptr && (mutex_observer->get_type() == mc::Transition::Type::MUTEX_ASYNC_LOCK ||
                                       mutex_observer->get_type() == mc::Transition::Type::MUTEX_TRYLOCK);
}

bool SpinDetector::take_kept(activity::MutexImpl* mutex)
{
  if (kept_ == nullptr || kept_ != mutex)
    return false;
  kept_   = nullptr;
  anchor_ = nullptr; // The loop is over
  return true;
}

void SpinDetector::on_execute(ActorImpl* self, const SimcallObserver* observer)
{
  if (const auto* mutex_observer = dynamic_cast<const MutexObserver*>(observer);
      mutex_observer != nullptr && mutex_observer->get_type() == mc::Transition::Type::MUTEX_UNLOCK)
    last_unlockers_[mutex_observer->get_mutex()->get_id()] = self->get_pid();
  else if (const auto* acquisition = dynamic_cast<const MutexAcquisitionObserver*>(observer))
    self->spin_detector_.on_acquisition(self, acquisition->get_mutex());
}

void SpinDetector::on_acquisition(const ActorImpl* self, activity::MutexImpl* mutex)
{
  // Taking a mutex last released by another actor may show what that actor did: the next iteration may differ
  if (auto unlocker = last_unlockers_.find(mutex->get_id());
      unlocker != last_unlockers_.end() && unlocker->second != self->get_pid())
    clean_ = false;
}

void SpinDetector::before_simcall(ActorImpl* self, const SimcallObserver* observer)
{
  if (waiting_for_ != nullptr || anchor_ == nullptr)
    return;
  if (kept_ != nullptr && takes_mutex(observer)) { // Not the expected iteration: do not hold the mutex any longer
    waiting_for_ = kept_;
    kept_        = nullptr;
    waiting_for_->get_iface().unlock();
    waiting_for_ = nullptr;
  }
  auto* mutex = get_mutex(observer);
  if (mutex != nullptr)
    used_.insert(mutex);
  else if (dynamic_cast<const ActorSleepSimcall*>(observer) == nullptr) // Sleeping changes nothing under the checker
    clean_ = false;
  if (taking_)
    took_since_fewest_ = true;
  taking_     = takes_mutex(observer);
  size_t held = count_held(self);
  if (held < fewest_held_) {
    fewest_held_       = held;
    took_since_fewest_ = false;
  }

  if (to_wait_ != nullptr && held <= wait_held_) {
    if (not told_)
      XBT_INFO("Actor %ld spins on a trylock of mutex %u: it waits for the mutex instead (model-check/spin-trylock). "
               "The next spins of this process are only logged at verbose level.",
               self->get_pid(), to_wait_->get_id());
    else
      XBT_VERB("Actor %ld spins on a trylock of mutex %u: it waits for the mutex instead", self->get_pid(),
               to_wait_->get_id());
    told_         = true;
    waiting_for_  = to_wait_;
    to_wait_      = nullptr;
    auto& to_wait = waiting_for_->get_iface();
    to_wait.lock();
    if (keep_)
      kept_ = waiting_for_;
    else
      to_wait.unlock();
    waiting_for_ = nullptr;
  }
}

void SpinDetector::on_trylock(const ActorImpl* self, activity::MutexImpl* mutex, bool success)
{
  if (waiting_for_ != nullptr)
    return;
  if (success) {
    if (mutex == anchor_) // The loop is over
      anchor_ = nullptr;
    else
      on_acquisition(self, mutex);
    return;
  }
  if (mutex == anchor_ && clean_ && std::all_of(written_.begin(), written_.end(), [](const auto& write) {
        return std::memcmp(reinterpret_cast<const void*>(write.first), write.second.data(), write.second.size()) == 0;
      })) {
    to_wait_   = mutex;
    wait_held_ = fewest_held_;
    keep_      = not took_since_fewest_;
  }
  restart(mutex);
}

void SpinDetector::on_write(uintptr_t where, size_t size)
{
  if (anchor_ == nullptr || not clean_ || waiting_for_ != nullptr)
    return;
  const auto* bytes = reinterpret_cast<const unsigned char*>(where);
  if (auto [write, inserted] = written_.try_emplace(where, bytes, bytes + size);
      not inserted && write->second.size() < size)
    clean_ = false; // A larger write at the same place: its tail was not saved
}
} // namespace simgrid::kernel::actor
