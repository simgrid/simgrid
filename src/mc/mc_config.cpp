/* Copyright (c) 2008-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/mc_config.hpp"
#include "src/mc/mc_environ.h"
#include "src/mc/mc_replay.hpp"
#include "src/mc/remote/mc_protocol.h"
#include "src/simgrid/sg_config.hpp"
#include "xbt/asserts.h"
#include "xbt/config.hpp"
#include <array>
#include <boost/algorithm/string.hpp>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <simgrid/modelchecker.h>
#include <string>
#include <vector>
#ifdef __linux__
#include <sys/personality.h>
#endif

XBT_LOG_EXTERNAL_DEFAULT_CATEGORY(xbt_cfg);

static simgrid::mc::ModelCheckingMode model_checking_mode = simgrid::mc::ModelCheckingMode::NONE;
simgrid::mc::ModelCheckingMode simgrid::mc::get_model_checking_mode()
{
  return model_checking_mode;
}
void simgrid::mc::set_model_checking_mode(simgrid::mc::ModelCheckingMode mode)
{
  model_checking_mode = mode;
}

static void _mc_cfg_cb_check(const char* spec, bool more_check = true)
{
  xbt_assert(sg_configuration_is_not_started() || MC_is_active() || MC_record_replay_is_active() || not more_check,
             "Specifying a %s is only allowed within the model-checker. Please use simgrid-mc, or specify this option "
             "after the replay path.",
             spec);
}

/* Replay (this part is enabled even if MC it disabled) */
simgrid::config::Flag<std::string> _sg_mc_record_path{
    "model-check/replay", "Model-check path to replay (as reported by SimGrid when a violation is reported)", "",
    [](std::string_view value) {
      using enum simgrid::mc::ModelCheckingMode;
      if (value.empty()) // Ignore default value
        return;
      if (simgrid::mc::get_model_checking_mode() != NONE && simgrid::mc::get_model_checking_mode() != REPLAY &&
          /* simgrid-mc will execve the binary to remove itself when this parameter is set */
          simgrid::mc::get_model_checking_mode() != CHECKER_SIDE)
        xbt_die("ERROR: Specifying a MC replay path is not allowed when running the model-checker in mode %s. "
                "Either remove the model-check/replay parameter, or execute your code out of simgrid-mc.",
                to_c_str(simgrid::mc::get_model_checking_mode()));
      simgrid::mc::set_model_checking_mode(REPLAY);
      MC_record_path() = value;
    }};
simgrid::config::Flag<bool> _sg_mc_autoreplay{
    "model-check/autoreplay", "Directly replay the execution leading to the detected problem (off by default)", false};

simgrid::config::Flag<bool> _sg_mc_timeout{
    "model-check/timeout", "Whether to enable timeouts for wait requests", false, [](bool) {
      _mc_cfg_cb_check("value to enable/disable timeout for wait requests", not MC_record_replay_is_active());
    }};

static simgrid::mc::ReductionMode cfg_mc_reduction_value;
static simgrid::config::Flag<std::string> cfg_mc_reduction{
    "model-check/reduction", "Specify the kind of exploration reduction (none, DPOR, ODPOR or UDPOR)", "dpor",
    [](std::string_view value) {
      using enum simgrid::mc::ReductionMode;
      if (value == "none") {
        cfg_mc_reduction_value = none;
      } else if (value == "dpor") {
        cfg_mc_reduction_value = dpor;
      } else if (value == "sdpor") {
        cfg_mc_reduction_value = sdpor;
      } else if (value == "odpor") {
        cfg_mc_reduction_value = odpor;
      } else if (value == "udpor") {
        cfg_mc_reduction_value = udpor;
      } else {
        xbt_die("configuration option 'model-check/reduction' must be one of the following: "
                " 'dpor', 'sdpor', 'odpor', or 'udpor'");
      }
    }};
simgrid::mc::ReductionMode simgrid::mc::get_model_checking_reduction()
{
  return cfg_mc_reduction_value;
}

static std::array<uintptr_t, 16> watched_addresses;
static size_t watched_count = 0;
static std::array<WatchedBlock, 16> watched_blocks;
static size_t watched_blocks_count = 0;

void add_mc_watch_address(uintptr_t address)
{
  xbt_assert(watched_count < watched_addresses.size(), "Cannot watch more than %zu addresses",
             watched_addresses.size());
  watched_addresses[watched_count++] = address;
}

/* Adds the item of a watch list that starts at item: a hexadecimal address, or actor:allocation+offset for the offset
 * in a block of the application (decimal numbers). Returns the end of the item, or nullptr if it is invalid. */
static const char* add_mc_watch_item(const char* item)
{
  char* end;
  unsigned long first = std::strtoul(item, &end, *item == '0' && (item[1] == 'x' || item[1] == 'X') ? 16 : 10);
  if (end == item)
    return nullptr;
  if (*end != ':') {
    if (item[0] != '0' || (item[1] != 'x' && item[1] != 'X')) // A decimal number alone is not a block
      return nullptr;
    add_mc_watch_address(first);
    return end;
  }
  const char* allocation = end + 1;
  unsigned long number   = std::strtoul(allocation, &end, 10);
  if (end == allocation || *end != '+')
    return nullptr;
  const char* offset = end + 1;
  unsigned long off  = std::strtoul(offset, &end, 10);
  if (end == offset)
    return nullptr;
  xbt_assert(watched_blocks_count < watched_blocks.size(), "Cannot watch more than %zu blocks", watched_blocks.size());
  watched_blocks[watched_blocks_count++] = {static_cast<aid_t>(first), number, off};
  return end;
}

// The environment is parsed without allocating memory, so that watching does not change the memory layout
static void parse_watch_environment()
{
  if (static bool environment_parsed = false; not environment_parsed) {
    environment_parsed = true;
    const char* value  = getenv(MC_ENV_WATCH); // Comma-separated items
    while (value != nullptr && *value != '\0') {
      const char* end = add_mc_watch_item(value);
      xbt_assert(end != nullptr && (*end == ',' || *end == '\0'), "Invalid value of %s: %s", MC_ENV_WATCH,
                 getenv(MC_ENV_WATCH));
      value = *end == ',' ? end + 1 : end;
    }
  }
}

std::span<const uintptr_t> get_mc_watch_addresses()
{
  parse_watch_environment();
  return {watched_addresses.data(), watched_count};
}

std::span<const WatchedBlock> get_mc_watch_blocks()
{
  parse_watch_environment();
  return {watched_blocks.data(), watched_blocks_count};
}

void watch_mc_allocation(aid_t actor, unsigned long allocation, uintptr_t where)
{
  for (auto const& block : get_mc_watch_blocks())
    if (block.actor == actor && block.allocation == allocation)
      add_mc_watch_address(where + block.offset);
}

std::vector<WatchedAccess>& get_mc_watched_accesses()
{
  static std::vector<WatchedAccess> accesses;
  return accesses;
}

// Whether the addresses of this process change from one execution to the next
static bool address_randomization_is_enabled()
{
#ifdef __linux__
  if (personality(0xffffffff) & ADDR_NO_RANDOMIZE)
    return false;
  int level = 1;
  std::ifstream("/proc/sys/kernel/randomize_va_space") >> level;
  return level != 0;
#else
  return true;
#endif
}
static simgrid::config::Flag<std::string> _cfg_mc_watch{
    "model-check/watch",
    "List of locations to watch during exploration, comma-separated: hexadecimal addresses, or actor:allocation+offset "
    "for an offset in a block of the application.",
    "", [](std::string_view value) {
      std::vector<std::string> result;
      if (value.empty())
        return;
      boost::algorithm::split(result, value, boost::is_any_of(","));
      bool addresses = false;
      for (const auto& s : result) {
        const char* end = add_mc_watch_item(s.c_str());
        if (end == nullptr || *end != '\0')
          throw std::invalid_argument("Invalid value for model-check/watch: " + s);
        addresses = addresses || s.find(':') == std::string::npos;
      }
      // The checker itself does not watch anything: it starts the application without address randomization
      if (addresses && simgrid::mc::get_model_checking_mode() != simgrid::mc::ModelCheckingMode::CHECKER_SIDE &&
          address_randomization_is_enabled())
        XBT_WARN("The address space randomization (ASLR) is enabled, so the addresses given to model-check/watch "
                 "probably do not match this execution. Run your program through simgrid-mc, which disables it "
                 "(e.g. simgrid-mc ./program --cfg=model-check/replay:...), or disable it with setarch -R.");
    }};

simgrid::config::Flag<int> _sg_mc_cached_states_interval{
    "model-check/cached-states-interval",
    "Specify how often a state factory shall be created. This enables fast state restore at the cost of wasted memory.",
    1000,
    [](int val) { xbt_assert(val >= 0, "The value of model-check/cached-states-interval must be positive or null"); }};

simgrid::config::Flag<int> _sg_mc_parallel_thread{
    "model-check/parallel-thread",
    "Specify how explorer should be launched in parallel. Each explorer will be a different separate thread spawned by "
    "McSimGrid.",
    1, [](int val) { xbt_assert(val >= 1, "The value of model-check/parallel-thread must be >= 1"); }};

simgrid::config::Flag<int> _sg_mc_eta_steps{
    "model-check/eta-steps",
    "If a non-zero X value is provided, the estimated number of states that remain to be explored will be displayed "
    "every X steps",
    0};

simgrid::config::Flag<std::string> _sg_mc_explore_algo{
    "model-check/exploration-algo",
    "Specify the type of search politic to use in MC algorithm",
    "DFS",
    {{"DFS",
      "Depth First Search order: this search politic is the one following the best the classical reduction algorithm."},
     {"BeFS",
      "Best First Search: this search politic allows for a better use of the strategy by augmenting the number of "
      "state choices available at runtime."},
     {"parallel",
      "parallel search: this work-in-progress aims at leveraging BeFS algorithm to heavily parallelize the search."}}};

simgrid::config::Flag<std::string> _sg_mc_strategy{
    "model-check/strategy",
    "Specify the kind of heuristic to use for guided model-checking",
    "none",
    {
        {"none", "No specific strategy: simply pick the first available transition and act as a DFS."},
        {"uniform", "No specific strategy: choices are made randomly based on a uniform sampling."},
        {"random-dfs", "Random choices as with uniform, but the BeFS exploration backtracks as a DFS, to the deepest "
                       "state that has something left to explore. Its memory then stays bounded as with a DFS."},
        {"pct", "Probabilistic Concurrency Testing: the actor with the highest random priority runs, and the priority "
                "of the running actor drops at a few random steps. Backtracks as random-dfs."},
    }};

simgrid::config::Flag<int> _sg_mc_random_seed{"model-check/rand-seed",
                                              "give a specific random seed to initialize the uniform distribution", 0,
                                              [](int) { _mc_cfg_cb_check("Random seed"); }};

simgrid::config::Flag<int> _sg_mc_pct_depth{
    "model-check/pct-depth", "Depth of the bugs targeted by the pct strategy: it changes priorities at depth-1 steps",
    3, [](int value) {
      _mc_cfg_cb_check("PCT depth");
      xbt_assert(value >= 1 && value <= static_cast<int>(MC_PCT_MAX_LOWERED) + 1,
                 "model-check/pct-depth must be between 1 and %u", MC_PCT_MAX_LOWERED + 1);
    }};
simgrid::config::Flag<int> _sg_mc_pct_steps{
    "model-check/pct-steps",
    "Expected number of transitions of a trace, among which the pct strategy draws its steps. A negative value -p "
    "selects the simple variant of POS instead, which draws all the priorities again with probability 1/p at each step",
    1000, [](int value) {
      _mc_cfg_cb_check("PCT steps");
      xbt_assert(value != 0, "model-check/pct-steps cannot be 0");
    }};

simgrid::config::Flag<bool> _sg_mc_one_way{
    "model-check/one-way",
    "Let the application choose the next transitions by itself whenever the exploration allows it (debugging option)",
    true, [](bool) { _mc_cfg_cb_check("one-way"); }};

simgrid::config::Flag<bool> _sg_mc_spin_trylock{
    "model-check/spin-trylock",
    "Make the actors that retry a failed trylock without any effect wait for the mutex instead (assumes that the loop "
    "waits for nothing else)",
    true, [](bool) { _mc_cfg_cb_check("spin-trylock"); }};

simgrid::config::Flag<int> _sg_mc_k_alternatives{"model-check/k-alternatives",
                                                 "value of k to be used for k-alternatives UDPOR algorithm", -1,
                                                 [](int) { _mc_cfg_cb_check("k-Alternatives"); }};

simgrid::config::Flag<bool> _sg_mc_comms_determinism{
    "model-check/communications-determinism", "Whether to enable the detection of communication determinism", false,
    [](bool) {
      _mc_cfg_cb_check("value to enable/disable the detection of determinism in the communications schemes");
    }};
simgrid::config::Flag<bool> _sg_mc_send_determinism{
    "model-check/send-determinism", "Enable/disable the detection of send-determinism in the communications schemes",
    false, [](bool) {
      _mc_cfg_cb_check("value to enable/disable the detection of send-determinism in the communications schemes");
    }};

simgrid::config::Flag<bool> _sg_mc_debug{
    "model-check/debug",
    "Whether to enable advance runtime verification. Those may be costly and therefore are desactivated by default.",
    false, [](bool) { _mc_cfg_cb_check("value to enable/disable advance runtime verification"); }};

simgrid::config::Flag<bool> _sg_mc_macro_states{
    "model-check/macro-states",
    "Whether BeFS with ODPOR fuses the chains of states of the atomics of one actor where nothing remains to explore "
    "into single states, to save memory. Only used by the sequential BeFS with ODPOR.",
    true, [](bool) { _mc_cfg_cb_check("value to enable/disable the macro-states"); }};

simgrid::config::Flag<bool> _sg_mc_debug_optimality{
    "model-check/debug-optimality",
    "Whether to enable advance runtime verification. Those may be costly and therefore are desactivated by default.",
    false, [](bool) { _mc_cfg_cb_check("value to enable/disable advance runtime verification"); }};

simgrid::config::Flag<bool> _sg_mc_output_lts{"model-check/output-lts",
                                              "Whether to print informations about the explored LTS.", false,
                                              [](bool) { _mc_cfg_cb_check("value to enable/disable LTS printing"); }};
// In a perfect world, We should use the already existing dot output system
// TODO

simgrid::config::Flag<std::string> _sg_mc_buffering{
    "smpi/buffering",
    "Buffering semantic to use for MPI (only used in MC)",
    "infty",
    {{"zero", "No system buffering: MPI_Send is blocking"},
     {"infty", "Infinite system buffering: MPI_Send returns immediately"}},
    [](std::string_view) { _mc_cfg_cb_check("buffering mode"); }};

simgrid::config::Flag<int> _sg_mc_max_traces{"model-check/max-traces",
                                             "Stop the BeFS exploration after that many explored traces (0: no limit)",
                                             0, [](int value) {
                                               _mc_cfg_cb_check("max traces");
                                               xbt_assert(value >= 0, "model-check/max-traces cannot be negative");
                                             }};
simgrid::config::Flag<int> _sg_mc_max_depth{"model-check/max-depth", "Maximal exploration depth (default: 100000)",
                                            100000, [](int) { _mc_cfg_cb_check("max depth value"); }};

simgrid::config::Flag<int> _sg_mc_transition_timeout{
    "model-check/transition-timeout",
    "Maximal time (in seconds) that an actor may run without reaching its next transition, before the exploration "
    "stops with an error (0: no limit)",
    10};

simgrid::config::Flag<int> _sg_mc_max_errors{
    "model-check/max-errors",
    "Maximal amount of errors to accept before stopping the exploration (negative value for no maximum).", 0};

simgrid::config::Flag<int> _sg_mc_befs_threshold{
    "model-check/befs-threshold",
    "Percentage of deviation from the best option allowed for the best first search. "
    "The algorithm switches if current * threshold / 100 > best. Use 100 to follow strict strategy and 0 to always "
    "fully explore traces before backtracking."
    "Must be a floating point value between 0 and 100",
    0, [](int val) { xbt_assert(0 <= val and val <= 100); }};

simgrid::config::Flag<std::string> _sg_mc_restart{
    "model-check/restart",
    "How the application is restarted to explore another trace",
    "fork",
    {{"exec", "Start a new application for each trace, without fork (needed by the multithreaded applications, such "
              "as Python and Java programs)"},
     {"fork", "Fork a new clone of the application, taken after its initialization"},
     {"reuse", "Restore the memory of the current clone in place, and fork a new one only when that cannot be done "
               "safely (Linux only)"}},
    [](std::string const& val) {
      if (val == "exec")
        _sg_mc_cached_states_interval = 0;
    }};

// XBT_ATTRIB_DEPRECATED_v405: the old names of model-check/restart, to remove after v4.5. Their callbacks also run when
// they are registered, with their default value: only the later calls come from the user.
static void deprecated_restart_option(const char* name, bool& registered, const char* value)
{
  if (not registered) {
    registered = true;
    return;
  }
  // XBT_ATTRIB_DEPRECATED_v405
  XBT_WARN("Option %s is deprecated and will be removed after v4.5: use --cfg=model-check/restart:%s instead", name,
           value);
  simgrid::config::set_value("model-check/restart", std::string(value));
}
static simgrid::config::Flag<bool> _sg_mc_nofork{
    "model-check/no-fork", "Deprecated: use model-check/restart:exec instead", false, [](bool val) {
      static bool registered = false;
      deprecated_restart_option("model-check/no-fork", registered, val ? "exec" : "fork");
    }};
static simgrid::config::Flag<bool> _sg_mc_restart_clones{
    "model-check/restart-clones", "Deprecated: use model-check/restart:reuse instead", false, [](bool val) {
      static bool registered = false;
      deprecated_restart_option("model-check/restart-clones", registered, val ? "reuse" : "fork");
    }};

simgrid::config::Flag<bool> _sg_mc_search_critical_transition{
    "model-check/search-critical",
    "Search for the critical transition. Note that it is disabled by default when asking for multiple errors in "
    "the program.",
    true};

simgrid::config::Flag<int> _sg_mc_soft_timeout{
    "model-check/timeout-soft",
    {"model-check/soft-timeout"},
    "If the exploration lasts more than this timeout (in seconds), gracefully exit at the next backtracking point.",
    -1};
