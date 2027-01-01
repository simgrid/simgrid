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
#include <climits>
#include <cstdint>
#include <cstring>
#ifdef __linux__
#include <link.h> // dl_iterate_phdr() and the TLS block of each module: glibc and musl
#endif
#include <malloc.h>
#include <utility>
#include <vector>

using namespace simgrid::mc::smemory;

XBT_LOG_EXTERNAL_DEFAULT_CATEGORY(smemory);

// Whether we are inside the observer, which must not observe itself (it may allocate memory, for instance)
static bool in_observer = false;

/* The thread-local storage of the system thread that runs the actors. sthread runs all of them on one system thread, so
 * they share its thread-local variables (errno, the thread_local variables of the application and of the libraries):
 * real threads cannot race on these variables, so their accesses are not recorded. The range of each module is its TLS
 * segment (PT_TLS), placed at the address of its block in this thread. The modules loaded or unloaded by dlopen() and
 * dlclose() change these blocks, and so does the first use in this thread of a variable of a module loaded by dlopen(),
 * whose block is allocated then: the ranges are checked again at the first access after each transition. */
#ifdef __linux__
namespace {
struct ThreadLocalBlocks {
  std::vector<std::pair<uintptr_t, uintptr_t>> ranges;
  uintptr_t low           = UINTPTR_MAX; // Bounds of all the blocks, to quickly dismiss the other addresses
  uintptr_t high          = 0;
  unsigned long long adds = 0; // Counts of the modules loaded and unloaded so far, when the ranges were computed
  unsigned long long subs = 0;
  bool missing            = false; // Whether a module had no block yet in this thread
  bool computed           = false;

  void compute()
  {
    ranges.clear();
    low      = UINTPTR_MAX;
    high     = 0;
    missing  = false;
    computed = true;
    dl_iterate_phdr(
        [](dl_phdr_info* info, size_t, void* data) {
          auto* self = static_cast<ThreadLocalBlocks*>(data);
          self->adds = info->dlpi_adds;
          self->subs = info->dlpi_subs;
          for (int i = 0; i < info->dlpi_phnum; i++) {
            if (info->dlpi_phdr[i].p_type != PT_TLS)
              continue;
            if (info->dlpi_tls_data == nullptr) { // Not allocated in this thread yet
              self->missing = true;
              continue;
            }
            auto start = reinterpret_cast<uintptr_t>(info->dlpi_tls_data);
            auto end   = start + info->dlpi_phdr[i].p_memsz;
            self->ranges.emplace_back(start, end);
            self->low  = std::min(self->low, start);
            self->high = std::max(self->high, end);
          }
          return 0;
        },
        this);
  }

  // Computes the ranges again if a module was loaded or unloaded, or if a block may have been allocated
  void update()
  {
    if (computed && not missing) {
      std::pair<unsigned long long, unsigned long long> counts;
      dl_iterate_phdr(
          [](dl_phdr_info* info, size_t, void* data) {
            *static_cast<std::pair<unsigned long long, unsigned long long>*>(data) = {info->dlpi_adds, info->dlpi_subs};
            return 1; // The counters are the same in all the modules
          },
          &counts);
      if (counts == std::make_pair(adds, subs))
        return;
    }
    compute();
  }

  bool contains(uintptr_t where) const
  {
    if (where < low || where >= high)
      return false;
    return std::ranges::any_of(ranges, [where](auto const& r) { return r.first <= where && where < r.second; });
  }
};
thread_local ThreadLocalBlocks thread_local_blocks;
thread_local unsigned long thread_local_blocks_checked = ULONG_MAX; // transition_count when they were last checked
} // namespace

static bool is_thread_local(uintptr_t where)
{
  if (thread_local_blocks_checked != simgrid::mc::smemory::transition_count) {
    thread_local_blocks_checked = simgrid::mc::smemory::transition_count;
    thread_local_blocks.update();
  }
  return thread_local_blocks.contains(where);
}
#else
static bool is_thread_local(uintptr_t)
{
  return false; // dl_iterate_phdr() does not give the TLS blocks elsewhere, but sthread is only built on Linux anyway
}
#endif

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

  if (issuer != nullptr && simgrid::kernel::actor::SpinDetector::is_enabled()) {
    if (type == MemOpType::Write)
      issuer->spin_detector_.on_write(where, size);
    else if (type == MemOpType::Free)
      issuer->spin_detector_.on_effect();
  }
  if (issuer != nullptr && type == MemOpType::Free)
    issuer->get_memory_trace()->create_free(where, size);
  else if (issuer != nullptr && not is_thread_local(where))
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
  simgrid::kernel::actor::AtomicSimcall observer{issuer, LiveBlocks::locate(where), size, kind, order};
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

// Records the allocation of a block, whose whole usable size is reset (the free() of the block writes all of it too)
static void record_allocation(void* ptr)
{
  if (ptr == nullptr || in_observer || not sthread_is_enabled())
    return;
  auto* issuer = simgrid::kernel::actor::ActorImpl::self();
  if (issuer == nullptr)
    return;
  in_observer = true;
  issuer->record_allocation(reinterpret_cast<uintptr_t>(ptr), malloc_usable_size(ptr));
  in_observer = false;
}

// Records the free of a block, and returns whether it is a block of the application
static bool record_free(void* ptr)
{
  if (ptr == nullptr || in_observer)
    return false;
  in_observer      = true;
  bool application = LiveBlocks::remove(reinterpret_cast<uintptr_t>(ptr));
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
  if (in_observer || not LiveBlocks::contains(reinterpret_cast<uintptr_t>(ptr)))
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
