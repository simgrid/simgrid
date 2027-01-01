/* Copyright (c) 2008-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/mc_base.hpp"
#include "src/kernel/EngineImpl.hpp"
#include "src/kernel/actor/SimcallObserver.hpp"

#include "src/mc/mc.h"
#include "src/mc/mc_config.hpp"
#include "src/mc/mc_replay.hpp"
#include "xbt/string.hpp"

#include <atomic>
#include <csignal>
#include <sys/time.h>

XBT_LOG_NEW_DEFAULT_CATEGORY(mc, "All MC categories");
bool simgrid_mc_replay_show_backtraces = false;

namespace simgrid::mc {

// Incremented before and after running the actors, so it is odd while they run
static std::atomic_uint watchdog_steps = 0;
// What to do of the SIGALRM when an actor does not reach its next transition
static struct sigaction watchdog_expiration;

static void on_watchdog_tick(int)
{
  static unsigned previous = 0; // Only used here, and this signal is blocked meanwhile
  const unsigned current   = watchdog_steps;
  if (current % 2 == 1 && current == previous) { // The same actors were already running at the previous tick
    sigaction(SIGALRM, &watchdog_expiration, nullptr);
    raise(SIGALRM); // Delivered when this handler returns
  }
  previous = current;
}

void start_transition_watchdog()
{
  if (_sg_mc_transition_timeout <= 0)
    return;

  if (static bool installed = false; not installed) {
    installed               = true;
    struct sigaction action = {};
    action.sa_handler       = on_watchdog_tick;
    action.sa_flags         = SA_RESTART;
    sigemptyset(&action.sa_mask);
    sigaction(SIGALRM, &action, &watchdog_expiration);
  }
  itimerval period          = {};
  period.it_interval.tv_sec = _sg_mc_transition_timeout;
  period.it_value           = period.it_interval;
  setitimer(ITIMER_REAL, &period, nullptr);
}

void stop_transition_watchdog()
{
  constexpr itimerval disarmed = {};
  setitimer(ITIMER_REAL, &disarmed, nullptr);
}

void execute_actors()
{
  auto* engine = kernel::EngineImpl::get_instance();

  XBT_DEBUG("execute_actors: %lu of %zu to run (%s)", engine->get_actor_to_run_count(), engine->get_actor_count(),
            (MC_record_replay_is_active() ? "replay active" : "no replay"));
  while (engine->has_actors_to_run()) {
    watchdog_steps++;
    engine->run_all_actors();
    watchdog_steps++;
    for (auto const& actor : engine->get_actors_that_ran()) {
      const kernel::actor::Simcall* req = &actor->simcall_;
      if (req->call_ != kernel::actor::Simcall::Type::NONE && not simgrid::mc::request_is_visible(req))
        actor->simcall_handle(0);
    }
  }
  XBT_DEBUG("all actors are done!");
}

std::string transition_timeout_message()
{
  return xbt::string_printf(
      "An actor ran for more than %d seconds without reaching its next transition (a synchronization, a "
      "communication, or any other call to SimGrid). It may loop forever without synchronizing with the others, for "
      "instance by spinning on a variable (maybe calling sched_yield()), or be blocked in a system call that SimGrid "
      "does not intercept (on a socket or a pipe, for instance). To find such a system call, replay the execution "
      "under strace -f: the last system calls of the program show the one that blocks. If the actor only needs more "
      "time, increase the limit with --cfg=model-check/transition-timeout:<seconds> (0 for no limit).",
      _sg_mc_transition_timeout.get());
}

static const char* warning_message =
    "WARNING: the checker seems to be behaving as an application. To verify McSimGrid itself, you must:\n"
    " * Use libsthread-bundled, that is built with `enable_lib_in_sthread` in cmake, to ensure that the SimGrid of\n"
    "   sthread does not interfere with the one living in the verified McSimGrid. This message shall disappear after\n"
    "   that. `simgrid-mc --sthread` uses this library when it was built.\n"
    " * Build the verified McSimGrid with the mclang and mclang++ of the verifying one (installed with it), so that\n"
    "   its data races and its atomics are observed, and without its own sthread (`enable_sthread=OFF`): its binaries\n"
    "   then load the libsthread of the verifying McSimGrid.\n"
    " * Use BeFS in the verifying McSimGrid: DFS recurses at each transition, and overflows its stack on the long\n"
    "   traces of the verified McSimGrid. It disables its checkpoints by itself, as the verified one starts\n"
    "   processes.\n"
    " * The traces are long (about 50,000 transitions for `s4u-mc-centralized-mutex 3 1`): explore random traces\n"
    "   (strategy random-dfs or pct, with pct-steps close to that length) rather than in order.\n"
    " * The application verified by the verified McSimGrid shall be short and simple, but you want it to NOT lead\n"
    "   to an assertion failure, to test more behaviors in the verified McSimGrid.\n"
    " * Make sure that this application is not intercepted by sthread, with\n"
    "   `export STHREAD_IGNORE_BINARY=s4u-mc-centralized-mutex`\n"
    " * Give the options of the verifying McSimGrid to its application side through STHREAD_ARGS, for instance\n"
    "   `export STHREAD_ARGS=--log=root.t:critical`. Otherwise, the engine of sthread takes its options from the\n"
    "   command line, and removes them: the verified McSimGrid then silently runs with its default options.\n"
    "\nIn practice, you may want to run something such as:\n"
    " verifying_build/bin/simgrid-mc --sthread --cfg=model-check/exploration-algo:BeFS \\\n"
    "    --cfg=model-check/reduction:odpor --cfg=model-check/strategy:pct --cfg=model-check/pct-steps:50000 \\\n"
    "  -- \\\n"
    "  verified_build/bin/simgrid-mc --cfg=model-check/reduction:odpor \\\n"
    "    --cfg=model-check/exploration-algo:parallel --cfg=model-check/parallel-thread:2 \\\n"
    "  -- \\\n"
    "  verified_build/examples/cpp/mc-centralized-mutex/s4u-mc-centralized-mutex 3 1 --log=root.t:critical";

/** @brief returns if there this transition can proceed in a finite amount of time
 *
 * It is used in the model-checker to not get into self-deadlock where it would execute a never ending transition.
 *
 * Only WAIT operations (on comm, on mutex, etc) can ever return false because they could lock the MC exploration.
 * Wait operations are OK and return true in only two situations:
 *  - if the wait will succeed immediately (if both peer of the comm are there already or if the mutex is available)
 *  - if a timeout is provided, because we can fire the timeout if the transition is not ready without blocking in this
 * transition for ever.
 * This is controlled in the is_enabled() method of the corresponding observers.
 */
bool actor_is_enabled(kernel::actor::ActorImpl* actor)
{
  xbt_assert(get_model_checking_mode() != ModelCheckingMode::CHECKER_SIDE, "%s", warning_message);

  // Now, we are in the client app, no need for remote memory reading.
  kernel::actor::Simcall* req = &actor->simcall_;

  if (req->observer_ != nullptr)
    return req->observer_->is_enabled();

  if (req->call_ == kernel::actor::Simcall::Type::NONE)
    return false;
  else
    /* The rest of the requests are always enabled */
    return true;
}

/* This is the list of requests that are visible from the checker algorithm.
 * Any other requests are handled right away on the application side.
 */
bool request_is_visible(const kernel::actor::Simcall* req)
{
  xbt_assert(get_model_checking_mode() != ModelCheckingMode::CHECKER_SIDE, "%s", warning_message);

  if (req->observer_ == nullptr)
    return false;
  return req->observer_->is_visible();
}

} // namespace simgrid::mc
