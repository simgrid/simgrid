/* Copyright (c) 2025-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "smemory_observer.h"
#include "simgrid/modelchecker.h"
#include "simgrid/simcall.hpp"
#include "src/kernel/actor/ActorImpl.hpp"
#include "src/kernel/actor/SimcallObserver.hpp"
#include "src/mc/mc_config.hpp"
#include "src/mc/mc_replay.hpp"
#include "src/mc/smemory/MemoryAccessTrace.hpp"
#include "src/sthread/sthread.h"
#include "xbt/log.h"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <malloc.h>
#include <unordered_set>

using namespace simgrid::mc::smemory;

XBT_LOG_EXTERNAL_DEFAULT_CATEGORY(smemory);

// Whether we are inside the observer, which must not observe itself (it may allocate memory, for instance)
static bool in_observer = false;

// Only the accesses of the application are observed. SimGrid runs with sthread disabled, also when the application
// calls it, and it may still run instrumented code: the dynamic linker binds its calls to the template functions
// instantiated by the application (e.g. std::char_traits<char>::copy) to the instrumented instances of the application.
static void create_memory_access(MemOpType type, uintptr_t where, uint64_t size)
{
  if (in_observer || not sthread_is_enabled())
    return;
  in_observer = true;

  bool watched = false;
  for (auto a : get_mc_watch_addresses()) {
    if (a == where) {
      watched = 1;
      break;
    }
  }
  auto* issuer = simgrid::kernel::actor::ActorImpl::self();
  if (watched) {
    if (simgrid::mc::get_model_checking_mode() == simgrid::mc::ModelCheckingMode::REPLAY) {
      // The replay shows where the accesses were done when it reports a data race on them
      get_mc_watched_accesses().push_back(
          {issuer ? issuer->get_pid() : -1, type != MemOpType::Read, 0, simgrid::xbt::Backtrace()});
    } else {
      XBT_INFO("%s access on the watched variable %p",
               type == MemOpType::Read    ? "READ"
               : type == MemOpType::Write ? "WRITE"
                                          : "FREE",
               (void*)where);
      xbt_backtrace_display_current();
    }
  }

  if (issuer != nullptr && type == MemOpType::Free)
    issuer->get_memory_trace()->create_free(where, size);
  else if (issuer != nullptr)
    issuer->get_memory_trace()->create_memory_access(type, where, size);
  in_observer = false;
}

void __mcsimgrid_write(uintptr_t where, uint64_t size)
{
  create_memory_access(MemOpType::Write, where, size);
}
void __mcsimgrid_read(uintptr_t where, uint64_t size)
{
  create_memory_access(MemOpType::Read, where, size);
}

/* Each atomic operation of the application becomes a transition: the actor issues a simcall right before the operation,
 * which then executes when the actor resumes, before any other actor runs. The model checker thus explores the orders
 * of the atomics, and the happens-before that they create goes through their transitions. Outside of the model checker,
 * the actors run one at a time anyway, so the operations need nothing. */
void __mcsimgrid_atomic(uintptr_t where, uint64_t size, AtomicKind kind, AtomicOrder order)
{
  if (in_observer || not sthread_is_enabled() || (not MC_is_active() && not MC_record_replay_is_active()))
    return;
  auto* issuer = simgrid::kernel::actor::ActorImpl::self();
  if (issuer == nullptr)
    return;
  sthread_disable(); // SimGrid itself must not be observed
  simgrid::kernel::actor::AtomicSimcall observer{issuer, where, size, kind, order};
  simgrid::kernel::actor::simcall_answered([] { /* The operation is done by the application */ }, &observer);
  sthread_enable();
}

#ifdef __GLIBC__
/* The allocation functions are intercepted, as ThreadSanitizer does: a new block resets the shadow memory of its range
 * (nothing done to that memory before its allocation can race with what is done after), and freeing a block writes it
 * whole (to report the races between a free and the accesses of other actors). The functions of the glibc are called
 * directly, since dlsym() itself allocates memory.
 *
 * Only the blocks allocated by the application are observed: SimGrid allocates and frees memory in the actors too, out
 * of the application code (sthread disabled), and freeing these blocks must not look like a write of the actor. */
extern "C" {
void* __libc_malloc(size_t size);
void* __libc_calloc(size_t count, size_t size);
void* __libc_realloc(void* ptr, size_t size);
void __libc_free(void* ptr);
void* __libc_memalign(size_t alignment, size_t size);
}

// The blocks allocated by the application and not freed yet. The set is never destroyed: its destructor would free its
// nodes through the intercepted free(), which would search them in the set under destruction (and some blocks may still
// be freed after the destruction of the static variables, when the program exits).
static std::unordered_set<void*>& application_blocks()
{
  static auto* blocks = new std::unordered_set<void*>();
  return *blocks;
}

// Records the allocation of a block, whose whole usable size is reset (the free() of the block writes all of it too)
static void record_allocation(void* ptr)
{
  if (ptr == nullptr || in_observer || not sthread_is_enabled())
    return;
  auto* issuer = simgrid::kernel::actor::ActorImpl::self();
  if (issuer == nullptr)
    return;
  in_observer = true;
  issuer->get_memory_trace()->create_allocation(reinterpret_cast<uintptr_t>(ptr), malloc_usable_size(ptr));
  application_blocks().insert(ptr);
  in_observer = false;
}

// Records the free of a block, and returns whether it is a block of the application
static bool record_free(void* ptr)
{
  if (ptr == nullptr || in_observer)
    return false;
  in_observer      = true;
  bool application = application_blocks().erase(ptr) > 0;
  in_observer      = false;
  if (application)
    create_memory_access(MemOpType::Free, reinterpret_cast<uintptr_t>(ptr), malloc_usable_size(ptr));
  return application;
}

void* malloc(size_t size)
{
  void* res = __libc_malloc(size);
  record_allocation(res);
  return res;
}
void* calloc(size_t count, size_t size)
{
  void* res = __libc_calloc(count, size);
  record_allocation(res);
  return res;
}
void* realloc(void* ptr, size_t size)
{
  if (ptr == nullptr)
    return malloc(size);
  if (in_observer || not application_blocks().contains(ptr))
    return __libc_realloc(ptr, size);
  // Copy the block of the application into a new one, so that the old one is freed by free() (maybe later)
  void* res = size == 0 ? nullptr : malloc(size);
  if (size != 0 && res == nullptr)
    return nullptr; // The old block is kept
  if (res != nullptr)
    memcpy(res, ptr, std::min(size, malloc_usable_size(ptr)));
  free(ptr);
  return res;
}
void free(void* ptr)
{
  // A block freed by an actor of the application is only freed at its next transition (see ActorImpl::delay_free())
  auto* issuer = sthread_is_enabled() ? simgrid::kernel::actor::ActorImpl::self() : nullptr;
  if (record_free(ptr) && issuer != nullptr) {
    in_observer = true;
    issuer->delay_free(ptr);
    in_observer = false;
  } else
    __libc_free(ptr);
}
void* memalign(size_t alignment, size_t size)
{
  void* res = __libc_memalign(alignment, size);
  record_allocation(res);
  return res;
}
void* aligned_alloc(size_t alignment, size_t size)
{
  return memalign(alignment, size);
}
int posix_memalign(void** res, size_t alignment, size_t size)
{
  *res = memalign(alignment, size);
  return *res == nullptr ? ENOMEM : 0;
}
#endif
