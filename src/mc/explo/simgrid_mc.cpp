/* Copyright (c) 2015-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/internal_config.h"
#include "src/mc/explo/Exploration.hpp"
#include "src/mc/explo/reduction/DPOR.hpp"
#include "src/mc/explo/reduction/NoReduction.hpp"
#include "src/mc/explo/reduction/ODPOR.hpp"
#include "src/mc/explo/reduction/Reduction.hpp"
#include "src/mc/explo/reduction/SDPOR.hpp"
#include "src/mc/mc_config.hpp"
#include "src/mc/mc_exit.hpp"
#include "src/simgrid/sg_config.hpp"
#include "xbt/asserts.h"
#include "xbt/log.h"
#include "xbt/log.hpp"
#include <algorithm>
#include <cstdlib>
#include <string>
#include <string_view>

#if HAVE_SMPI
#include "smpi/smpi.h"
#endif

#include <iostream>
#ifdef __linux__
#include <sys/personality.h>
#endif

XBT_LOG_EXTERNAL_DEFAULT_CATEGORY(mc);
XBT_LOG_EXTERNAL_CATEGORY(mc_dfs);

using namespace simgrid::mc;

int main(int argc, char** argv)
{
  xbt_assert(argc >= 2, "Missing arguments. Which executable shall we verify today?");

  // Currently, we need this before sg_config_init:
  simgrid::mc::set_model_checking_mode(simgrid::mc::ModelCheckingMode::CHECKER_SIDE);

#ifdef __linux__
  // Disable the address space randomization in the processes that we start (explored or replayed application), so that
  // the addresses are the same from one execution to the next. This does not change the address space of this process.
  personality(personality(0xffffffff) | ADDR_NO_RANDOMIZE);
#endif

  // The initialization function can touch argv.
  // We make a copy of argv before modifying it in order to pass the original value to the model-checked application:
  std::vector<char*> argv_copy{argv, argv + argc + 1};

  xbt_log_init(&argc, argv);
#if HAVE_SMPI
  smpi_init_options(); // that's OK to call it twice, and we need it ASAP
#endif
  bool want_sthread            = false;
  bool want_no_sthread         = false;
  bool replay                  = false;
  const std::string replay_arg = "--cfg=model-check/replay:";
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--sthread") == 0)
      want_sthread = true;
    if (strcmp(argv[i], "--no-sthread") == 0)
      want_no_sthread = true;

    if (std::string(argv[i]).compare(0, replay_arg.size(), replay_arg) == 0)
      replay = true;
  }

#ifdef STHREAD_PATH /* only on Linux for now */
  std::string sthread_path = STHREAD_PATH;
#ifdef STHREAD_BUNDLED_PATH
  // The bundled version is faster, but it does not see the MPI ranks of the programs started by smpirun
  if (getenv("SMPI_GLOBAL_SIZE") == nullptr)
    sthread_path = STHREAD_BUNDLED_PATH;
#endif
#endif

  if (replay) {
    /* Prepare the execve parameters, from the original command line (xbt_log_init removed the --log options) */
    std::vector<char*> params;
    int i = 1;
    // Search the command line for the executable name
    while (argv_copy[i] != nullptr && argv_copy[i][0] == '-')
      i++;
    // Push the executable and all its options
    while (argv_copy[i] != nullptr) {
      params.push_back(argv_copy[i]);
      i++;
    }
    // Pass the options of simgrid-mc (before the executable name, except "--sthread") to the application, the replay
    // path first, as some options are only accepted once it is set. Under sthread, they go through STHREAD_ARGS, after
    // the options it already holds: the engine of sthread would otherwise parse the whole command line, including the
    // options of the verified program. This also applies without --sthread when STHREAD_ARGS is set, as sthread then
    // ignores the command line (the application may be linked with sthread, or preloaded through model-check/setenv).
    std::vector<char*> options;
    for (i = 1; argv_copy[i] != nullptr && argv_copy[i][0] == '-'; i++)
      if (strcmp(argv_copy[i], "--sthread") != 0)
        options.push_back(argv_copy[i]);
    std::ranges::stable_partition(options, [&replay_arg](const char* option) {
      return std::string_view(option).starts_with(replay_arg);
    });
    if (const char* env = getenv("STHREAD_ARGS"); want_sthread || env != nullptr) {
      std::string args = env == nullptr ? "" : env;
      for (const char* option : options)
        args += (args.empty() ? "" : " ") + std::string(option);
      setenv("STHREAD_ARGS", args.c_str(), 1);
    } else {
      params.insert(params.end(), options.begin(), options.end());
    }
    params.push_back(nullptr);

    // Apply model-check/setenv to the replayed program, as the exploration does (the configuration is not parsed here)
    const std::string setenv_arg = "--cfg=model-check/setenv:";
    for (i = 1; argv_copy[i] != nullptr && argv_copy[i][0] == '-'; i++) {
      std::string_view vars(argv_copy[i]);
      if (not vars.starts_with(setenv_arg))
        continue;
      vars.remove_prefix(setenv_arg.size());
      while (not vars.empty()) {
        auto end   = std::min(vars.find(';'), vars.size());
        auto var   = vars.substr(0, end);
        auto equal = var.find('=');
        xbt_assert(equal != std::string_view::npos,
                   "The 'model-check/setenv' parameter must be like 'AZE=aze', but '%.*s' contains no equal sign.",
                   static_cast<int>(var.size()), var.data());
        setenv(std::string(var.substr(0, equal)).c_str(), std::string(var.substr(equal + 1)).c_str(), 1);
        vars.remove_prefix(std::min(end + 1, vars.size()));
      }
    }

    // Honor sthread, after model-check/setenv so that both preloads are kept
#ifdef STHREAD_PATH /* only on Linux for now */
    if (want_sthread) {
      const char* env   = getenv("LD_PRELOAD");
      std::string value = sthread_path + (env == nullptr ? "" : std::string(":") + env);
      setenv("LD_PRELOAD", value.c_str(), 1);
    } else if (want_no_sthread) {
      unsetenv("LD_PRELOAD");
    }
#endif

    /* Actually exec the child (in replay mode) */
    execvp(params[0], params.data());
    perror("Error while starting the replay");
    std::cerr << "Please make sure that the binary exists and is executable. The command line was:\n  ";
    for (const auto* p : params)
      std::cerr << " '" << p << "'";
    std::cerr << "\nExiting now.\n";
    xbt_abort();
  }

  Exploration::set_command_line({argv_copy.begin(), argv_copy.end() - 1}); // Without the final nullptr
  sg_config_init(&argc, argv);
#ifdef STHREAD_PATH /* only on Linux for now */
  if (want_sthread) {
    auto val = simgrid::config::get_value<std::string>("model-check/setenv");
    if (not val.empty())
      val += ";";
    val += "LD_PRELOAD=" + sthread_path;
    simgrid::config::set_value("model-check/setenv", val);
  }
#else
  xbt_assert(not want_sthread && not want_no_sthread,
             "sthread is not ported to that operating system yet. You should try it under Linux.");
#endif

  simgrid::xbt::install_exception_handler();

  // Set the model-check/debug config item when the enabled logs require this setting to find the parts they need
  if (XBT_LOG_ISENABLED(mc_dfs, xbt_log_priority_debug))
    simgrid::s4u::Engine::set_config("model-check/debug:true");

  std::unique_ptr<Exploration> explo;
  std::unique_ptr<Reduction> reduction;
  switch (get_model_checking_reduction()) {
    case simgrid::mc::ReductionMode::dpor:
      reduction = std::make_unique<DPOR>();
      break;
    case ReductionMode::none:
      reduction = std::make_unique<NoReduction>();
      break;
    case ReductionMode::sdpor:
      reduction = std::make_unique<SDPOR>();
      break;
    case ReductionMode::odpor:
      reduction = std::make_unique<ODPOR>();
      break;

    case ReductionMode::udpor: /* This is a specific checker */
      xbt_assert(!_sg_mc_comms_determinism && !_sg_mc_send_determinism,
                 "UDPOR cannot be activated with communication determinism.");
      /* Only DFS (the default value) is accepted with UDPOR */
      xbt_assert(_sg_mc_explore_algo != "parallel" && _sg_mc_explore_algo != "BeFS",
                 "UDPOR cannot be activated with the %s exploration algorithm.", _sg_mc_explore_algo.get().c_str());
      break;
  }

  ExitStatus status;
  try { // The application may already fail while the exploration starts it
    if (_sg_mc_comms_determinism || _sg_mc_send_determinism)
      explo = std::unique_ptr<Exploration>(create_communication_determinism_checker(argv_copy, std::move(reduction)));
    else if (get_model_checking_reduction() == ReductionMode::udpor)
      explo = std::unique_ptr<Exploration>(create_udpor_checker(argv_copy));
    else if (_sg_mc_explore_algo == "DFS")
      explo = std::unique_ptr<Exploration>(create_dfs_exploration(argv_copy, std::move(reduction)));
    else if (_sg_mc_explore_algo == "parallel")
      explo = std::unique_ptr<Exploration>(create_parallelized_exploration(argv_copy, std::move(reduction)));
    else
      explo = std::unique_ptr<Exploration>(create_befs_exploration(argv_copy, std::move(reduction)));

    if (explo->empty()) {
      std::cerr
          << "Your program did not do any transition before terminating. I won't try to verify it, but that's OK.\n";
      exit(0);
    }
    explo->run();
    if (explo->errors_seen() > 0) {
      status = ExitStatus::DEADLOCK; // The other error cases will result in exceptions caught just after
    } else {
      status = ExitStatus::SUCCESS;
    }
  } catch (const McError& e) {
    status = e.value;
  } catch (const McWarning& e) {
    status = e.value;
  } catch (const McDataRace& e) {
    explo->report_data_race(e);
    status = e.value;
  }
  return static_cast<int>(status);
}
