/* Copyright (c) 2018-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef MC_CONFIG_HPP
#define MC_CONFIG_HPP

#include "simgrid/forward.h"
#include "xbt/backtrace.hpp"
#include "xbt/base.h"
#include <cstdint>
#include <span>
#include <vector>
#include <xbt/config.hpp>

/********************************** Configuration of MC **************************************/
namespace simgrid::mc {
XBT_DECLARE_ENUM_CLASS(ReductionMode, none, dpor, sdpor, odpor, udpor);
XBT_DECLARE_ENUM_CLASS(ModelCheckingMode, NONE, APP_SIDE, CHECKER_SIDE, REPLAY);
XBT_PUBLIC ReductionMode get_model_checking_reduction();
XBT_PUBLIC ModelCheckingMode get_model_checking_mode();
XBT_PUBLIC void set_model_checking_mode(ModelCheckingMode mode);
}; // namespace simgrid::mc

extern XBT_PUBLIC simgrid::config::Flag<std::string> _sg_mc_buffering;
extern XBT_PRIVATE simgrid::config::Flag<int> _sg_mc_checkpoint;
extern XBT_PUBLIC simgrid::config::Flag<std::string> _sg_mc_property_file;
extern XBT_PUBLIC simgrid::config::Flag<bool> _sg_mc_comms_determinism;
extern XBT_PUBLIC simgrid::config::Flag<bool> _sg_mc_send_determinism;
extern XBT_PUBLIC simgrid::config::Flag<bool> _sg_mc_debug;
extern XBT_PUBLIC simgrid::config::Flag<bool> _sg_mc_debug_optimality;
extern XBT_PRIVATE simgrid::config::Flag<bool> _sg_mc_macro_states;
extern XBT_PUBLIC simgrid::config::Flag<bool> _sg_mc_output_lts;
extern XBT_PRIVATE simgrid::config::Flag<bool> _sg_mc_autoreplay;
extern XBT_PRIVATE simgrid::config::Flag<bool> _sg_mc_timeout;
extern XBT_PRIVATE simgrid::config::Flag<int> _sg_mc_max_depth;
extern XBT_PRIVATE simgrid::config::Flag<int> _sg_mc_max_traces;
extern XBT_PRIVATE simgrid::config::Flag<int> _sg_mc_transition_timeout;
extern XBT_PRIVATE simgrid::config::Flag<int> _sg_mc_max_errors;
extern XBT_PRIVATE simgrid::config::Flag<int> _sg_mc_befs_threshold;
extern XBT_PRIVATE simgrid::config::Flag<int> _sg_mc_random_seed;
extern XBT_PRIVATE simgrid::config::Flag<int> _sg_mc_pct_depth;
extern XBT_PRIVATE simgrid::config::Flag<int> _sg_mc_pct_steps;
extern XBT_PRIVATE simgrid::config::Flag<bool> _sg_mc_one_way;
extern XBT_PRIVATE simgrid::config::Flag<bool> _sg_mc_spin_trylock;
extern XBT_PRIVATE simgrid::config::Flag<int> _sg_mc_parallel_thread;
extern XBT_PRIVATE simgrid::config::Flag<int> _sg_mc_eta_steps;
extern XBT_PRIVATE simgrid::config::Flag<int> _sg_mc_k_alternatives;
extern XBT_PRIVATE simgrid::config::Flag<std::string> _sg_mc_dot_output_file;
extern XBT_PUBLIC simgrid::config::Flag<std::string> _sg_mc_strategy;
extern XBT_PUBLIC simgrid::config::Flag<std::string> _sg_mc_explore_algo;
extern XBT_PUBLIC simgrid::config::Flag<int> _sg_mc_cached_states_interval;
extern XBT_PUBLIC simgrid::config::Flag<bool> _sg_mc_nofork;
extern XBT_PUBLIC simgrid::config::Flag<bool> _sg_mc_restart_clones;
extern XBT_PUBLIC simgrid::config::Flag<bool> _sg_mc_search_critical_transition;
extern XBT_PUBLIC simgrid::config::Flag<int> _sg_mc_soft_timeout;
/** The addresses watched with model-check/watch, or with the environment variable MC_ENV_WATCH. They are kept in a
 *  fixed array and the variable is parsed without allocating memory, so that watching an address does not change the
 *  addresses of the application. */
XBT_PUBLIC std::span<const uintptr_t> get_mc_watch_addresses();
XBT_PUBLIC void add_mc_watch_address(uintptr_t address);

/** A location given by its block, which does not depend on the memory layout: the offset in the given allocation of the
 *  given actor (numbered from 1, in the order of its allocations). Its address is watched once this block is allocated.
 */
struct WatchedBlock {
  aid_t actor;
  unsigned long allocation;
  size_t offset;
};
XBT_PUBLIC std::span<const WatchedBlock> get_mc_watch_blocks();
/** Watches the location of a watched block, if where is the given allocation of the given actor */
XBT_PUBLIC void watch_mc_allocation(aid_t actor, unsigned long allocation, uintptr_t where);

/** An access to a watched address, recorded during the replay to show where it was done if it races */
struct WatchedAccess {
  aid_t actor;
  bool is_write;
  unsigned segment_end; // Rank of the next transition of this actor in the replayed path (0 until it is executed)
  simgrid::xbt::Backtrace backtrace;
};
extern XBT_PUBLIC std::vector<WatchedAccess>& get_mc_watched_accesses();

#endif
