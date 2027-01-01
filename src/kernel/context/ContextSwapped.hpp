/* Copyright (c) 2009-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_KERNEL_CONTEXT_SWAPPED_CONTEXT_HPP
#define SIMGRID_KERNEL_CONTEXT_SWAPPED_CONTEXT_HPP

#include "src/internal_config.h" // HAVE_SANITIZER_*
#include "src/kernel/context/Context.hpp"
#include "src/xbt/parmap.hpp"

#include <memory>
#include <vector>

namespace simgrid::kernel::context {
class SwappedContext;
} // namespace simgrid::kernel::context

/* Use extern "C" to make sure that this symbol is easy to recognize by name, even on exotic platforms */
extern "C" XBT_ATTRIB_NORETURN void smx_ctx_wrapper(simgrid::kernel::context::SwappedContext* context);

namespace simgrid::kernel::context {

class SwappedContextFactory : public ContextFactory {
  friend SwappedContext; // Reads whether we are in parallel mode
public:
  SwappedContextFactory()                             = default;
  SwappedContextFactory(const SwappedContextFactory&) = delete;
  SwappedContextFactory& operator=(const SwappedContextFactory&) = delete;
  ~SwappedContextFactory() override;
  void run_all(std::vector<actor::ActorImpl*> const& actors) override;

  void register_before_context_switch_hook(void (*fn)(SwappedContext*, SwappedContext*)) { before_context_switch_hook_ = fn; }

protected:
  void (*before_context_switch_hook_)(SwappedContext*, SwappedContext*) = nullptr;

private:
  /* For the sequential execution */
  unsigned long process_index_     = 0;       // next actor to execute
  SwappedContext* maestro_context_ = nullptr; // save maestro's context

  /* For the parallel execution, will be created lazily with the right parameters if needed (ie, in parallel) */
  std::unique_ptr<simgrid::xbt::Parmap<actor::ActorImpl*>> parmap_{nullptr};

  /* The stacks of the terminated actors, kept for the next ones: a new stack costs its allocation (a system call and a
   * guard page to protect when the stacks are guarded), the zeroing of each page that it touches, and its release.
   * Short-lived actors pay it again and again. The stacks keep their guard page. The contexts are only created and
   * destroyed by maestro, so this needs no lock. */
  struct CachedStack {
    unsigned char* stack;
    size_t size;
  };
  static constexpr size_t stack_cache_capacity_ = 16;
  std::vector<CachedStack> stack_cache_;
};

class SwappedContext : public Context {
  friend void ::smx_ctx_wrapper(simgrid::kernel::context::SwappedContext*);
  friend SwappedContextFactory; // Releases the cached stacks

public:
  SwappedContext(std::function<void()>&& code, actor::ActorImpl* get_actor, SwappedContextFactory* factory);
  SwappedContext(const SwappedContext&) = delete;
  SwappedContext& operator=(const SwappedContext&) = delete;
  ~SwappedContext() override;

  void suspend() override;
  virtual void resume();
  virtual void before_context_switch(SwappedContext* to) { /* no-op; overridden by language bindings */ }

  void swap_into(SwappedContext* to);

protected:
  unsigned char* get_stack() const { return stack_; }
  unsigned char* get_stack_bottom() const; // Depending on the stack direction, its bottom (that Boost::make_fcontext
                                           // needs) may be the lower or higher end

  // With ASan, after a context switch, check that the originating context is the expected one (see BoostContext)
  void verify_previous_context(const SwappedContext* context) const;

private:
  static thread_local SwappedContext* worker_context_;

  static unsigned char* allocate_stack(size_t size);
  static void release_stack(unsigned char* stack, size_t size);

  unsigned char* stack_ = nullptr; // the thread stack
  SwappedContextFactory& factory_; // for sequential and parallel run_all()

#if HAVE_VALGRIND_H
  unsigned int valgrind_stack_id_ = 0;
#endif
#if HAVE_SANITIZER_ADDRESS_FIBER_SUPPORT
  const void* asan_stack_   = nullptr;
  size_t asan_stack_size_   = 0;
  SwappedContext* asan_ctx_ = nullptr;
  bool asan_stop_           = false;
#endif
#if HAVE_SANITIZER_THREAD_FIBER_SUPPORT
  void* tsan_fiber_;
#endif

  virtual void swap_into_for_real(SwappedContext* to) = 0; // Defined in Raw, Boost and UContext subclasses
};

inline void SwappedContext::verify_previous_context(XBT_ATTRIB_UNUSED const SwappedContext* context) const
{
#if HAVE_SANITIZER_ADDRESS_FIBER_SUPPORT
  xbt_assert(this->asan_ctx_ == context);
#endif
}

} // namespace simgrid::kernel::context
#endif
