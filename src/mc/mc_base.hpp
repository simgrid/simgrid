/* Copyright (c) 2008-2025. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_BASE_HPP
#define SIMGRID_MC_BASE_HPP

#include "simgrid/forward.h"
#include <vector>

#include <string>

namespace simgrid::mc {

/** Execute everything which is invisible
 *
 *  Execute all the processes that are ready to run and all invisible simcalls
 *  iteratively until there doesn't remain any. At this point, the function
 *  returns to the caller which can handle the visible (and ready) simcalls.
 */
XBT_PRIVATE void execute_actors();

/** Start watching the actors run by execute_actors() in this process: they get a SIGALRM if they do not reach their
 * next transition within model-check/transition-timeout seconds (at most twice that time). By default, this kills the
 *  application, and the checker reports it (see Exploration::report_crash()).
 *
 *  A periodic timer checks that the actors progress, which is cheaper than setting an alarm for each transition. As
 *  timers are not inherited through fork(), this must be called again in the forked processes. */
XBT_PRIVATE void start_transition_watchdog();
/** To be called before exec(), which keeps the timers but not the signal handlers */
XBT_PRIVATE void stop_transition_watchdog();

/** The explanation given when an actor exceeds model-check/transition-timeout, in exploration and in replay */
XBT_PRIVATE std::string transition_timeout_message();

XBT_PRIVATE extern std::vector<double> processes_time;

/** Execute a given simcall */
XBT_PRIVATE void handle_simcall(kernel::actor::Simcall* req, int req_num);

/** Is the process ready to execute its simcall?
 *
 *  This is true if the request associated with the process is ready.
 *
 *  Most requests are always enabled but WAIT and WAITANY
 *  are not always enabled: a WAIT where the communication does not
 *  have both a source and a destination yet is not enabled
 *  (unless timeout is enabled in the wait and enabled in SimGridMC).
 */
XBT_PRIVATE bool actor_is_enabled(kernel::actor::ActorImpl* process);

/** Check if the given simcall is visible */
XBT_PRIVATE bool request_is_visible(const kernel::actor::Simcall* req);
} // namespace simgrid::mc

#endif
