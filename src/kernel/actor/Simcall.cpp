/* Copyright (c) 2010-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/kernel/actor/Simcall.hpp"
#include "simgrid/modelchecker.h"
#include "simgrid/s4u/Host.hpp"
#include "src/kernel/EngineImpl.hpp"
#include "src/kernel/actor/ActorImpl.hpp"
#include "src/kernel/actor/SimcallObserver.hpp"
#include "src/kernel/context/Context.hpp"
#include "src/mc/mc_replay.hpp"
#include "src/mc/smemory/MemoryAccessTrace.hpp"
#include "xbt/log.h"

#include <boost/core/demangle.hpp>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(ker_simcall, kernel, "transmuting from user request into kernel handlers");

namespace simgrid::kernel::actor {

/** @brief returns a printable string representing a simcall */
const char* Simcall::get_cname() const
{
  if (observer_ != nullptr) {
    static std::string name;
    name              = boost::core::demangle(typeid(*observer_).name());
    const char* cname = name.c_str();
    if (name.rfind("simgrid::kernel::", 0) == 0)
      cname += 17; // strip prefix "simgrid::kernel::"
    return cname;
  } else {
    return to_c_str(call_);
  }
}
ObjectAccessSimcallItem::ObjectAccessSimcallItem()
{
  take_ownership();
}
void ObjectAccessSimcallItem::take_ownership()
{
  simcall_owner_ = ActorImpl::self();
}

} // namespace simgrid::kernel::actor

static void simcall(simgrid::kernel::actor::Simcall::Type call, std::function<void()> const& code,
                    simgrid::kernel::actor::SimcallObserver* observer)
{
  auto* self = simgrid::kernel::actor::ActorImpl::self();
  if (simgrid::kernel::actor::SpinDetector::is_enabled() &&
      not simgrid::kernel::EngineImpl::get_instance()->is_maestro(self))
    self->spin_detector_.before_simcall(self, observer); // May first lock and unlock a mutex that the actor spins on
  simgrid::mc::smemory::transition_count++;
  self->simcall_.call_     = call;
  self->simcall_.code_     = &code;
  self->simcall_.observer_ = observer;
  if (simgrid::kernel::EngineImpl::get_instance()->is_maestro(self)) {
    self->simcall_handle(0);
  } else {
    XBT_DEBUG("Yield process '%s' on simcall %s", self->get_cname(), self->simcall_.get_cname());
    try {
      self->yield();
    } catch (...) {
      // The simcall was answered with an exception. The observer lives on the stack of the caller: forget about it
      // before leaving, or the next simcall would use a dangling pointer.
      self->simcall_.observer_ = nullptr;
      throw;
    }
  }
  self->simcall_.observer_ = nullptr;
}

void simcall_run_answered(std::function<void()> const& code, simgrid::kernel::actor::SimcallObserver* observer)
{
  // The function `code` is called in kernel mode (either because we are already in maestor or after a context switch)
  // and simcall_answer() is called
  simcall(simgrid::kernel::actor::Simcall::Type::RUN_ANSWERED, code, observer);
}

void simcall_run_blocking(std::function<void()> const& code, simgrid::kernel::actor::SimcallObserver* observer)
{
  // The function `code` is called in kernel mode (either because we are already in maestor or after a context switch)
  // BUT simcall_answer IS NOT CALLED
  simcall(simgrid::kernel::actor::Simcall::Type::RUN_BLOCKING, code, observer);
}
