/* Copyright (c) 2014-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/mc_record.hpp"
#include "simgrid/forward.h"
#include "src/kernel/EngineImpl.hpp"
#include "src/kernel/actor/ActorImpl.hpp"
#include "src/mc/explo/odpor/Execution.hpp"
#include "src/mc/explo/odpor/RaceDetector.hpp"
#include "src/mc/mc_base.hpp"
#include "src/mc/mc_config.hpp"
#include "src/mc/mc_environ.h"
#include "src/mc/mc_exit.hpp"
#include "src/mc/mc_replay.hpp"
#include "src/mc/transition/Transition.hpp"
#include "xbt/asserts.h"
#include "xbt/string.hpp"

#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <unistd.h>
#include <vector>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_record, mc, "Logging specific to MC record/replay facility");

namespace simgrid::mc {

// Create a model check transition with the memory access so we can feed the Execution structure
// which executes the FastTrack algorithm in order to find data races
static TransitionPtr create_mc_transition(kernel::actor::ActorImpl* actor, Channel& app_side, Channel& checker_side)
{

  actor->simcall_.observer_->serialize(app_side);
  actor->get_memory_trace()->serialize(app_side);
  actor->get_memory_trace()->clear(); // The next segment of the actor starts
  xbt_assert(app_side.send() == 0, "Could not send response: %s", strerror(errno));

  auto* t = deserialize_transition((unsigned)actor->get_pid(), actor->get_restart_count(), checker_side);
  t->deserialize_memory_tracker(checker_side);

  return t;
}

// The message of on_replay_timeout(), built beforehand as a signal handler cannot format it
static std::string replay_timeout_message;
[[noreturn]] static void on_replay_timeout(int)
{
  [[maybe_unused]] auto written = write(STDERR_FILENO, replay_timeout_message.data(), replay_timeout_message.size());
  _exit(static_cast<int>(ExitStatus::TRANSITION_TIMEOUT));
}

void RecordTrace::replay() const
{
  // Explain why the replay stops if an actor does not reach its next transition
  replay_timeout_message =
      "\n** AN ACTOR DOES NOT REACH ITS NEXT TRANSITION **\n" + transition_timeout_message() + "\n";
  signal(SIGALRM, on_replay_timeout);
  start_transition_watchdog();

  simgrid::mc::execute_actors();
  auto* engine = kernel::EngineImpl::get_instance();

  int frame_count = 1;
  if (xbt_log_no_loc)
    XBT_INFO("The backtrace of each transition will not be shown because of --log=no_loc");
  else
    simgrid_mc_replay_show_backtraces = true;

  // Two channels connected in memory, to feed the race detector as the model checker would be. A socket would block
  // when a transition exceeds its capacity, as nobody would read it while it is written.
  auto app_side     = std::make_unique<Channel>();
  auto checker_side = std::make_unique<Channel>();
  app_side->connect_loopback(*checker_side);

  auto exec = std::make_unique<odpor::Execution>();
#if SIMGRID_HAVE_MC
  odpor::RaceDetector race_detector;
#endif

  for (const simgrid::mc::Transition* transition : transitions_) {
    kernel::actor::ActorImpl* actor = engine->get_actor_by_pid(transition->aid_.value());
    xbt_assert(actor != nullptr, "Unexpected actor (id:%d).", transition->aid_.c_val());
    const kernel::actor::Simcall* simcall = &(actor->simcall_);
    xbt_assert(simgrid::mc::request_is_visible(simcall), "Simcall %s of actor %s is not visible.", simcall->get_cname(),
               actor->get_cname());

    const int chunk = frame_count++;
    XBT_INFO("***********************************************************************************");
    XBT_INFO("* Path chunk #%d '%d/%i' Actor %s(pid:%ld): %s", chunk, transition->aid_.c_val(),
             transition->times_considered_, simcall->issuer_->get_cname(), simcall->issuer_->get_pid(),
             simcall->observer_->to_string().c_str());
    XBT_INFO("***********************************************************************************");
    if (not mc::actor_is_enabled(actor))
      simgrid::kernel::EngineImpl::get_instance()->display_all_actor_status();

    xbt_assert(simgrid::mc::actor_is_enabled(actor), "Actor %s (simcall %s) is not enabled.", actor->get_cname(),
               simcall->get_cname());

    // Execute the request:
    simcall->issuer_->simcall_handle(transition->times_considered_);
    // The watched accesses that this actor did before this transition belong to the segment that it ends
    for (auto& access : get_mc_watched_accesses())
      if (access.actor == actor->get_pid() && access.segment_end == 0)
        access.segment_end = chunk;

    xbt_assert(simcall->observer_ != nullptr, "null observer, :'(");

#if SIMGRID_HAVE_MC
    exec->push_transition(create_mc_transition(actor, *app_side.get(), *checker_side.get()));
    try {
      race_detector.check(*exec);
    } catch (const McDataRace& e) {
      // Find where an access was done, if its address was watched. Prefer an access of the same type in its segment.
      auto find_source = [](Epoch epoch, smemory::MemOpType type) -> const WatchedAccess* {
        const WatchedAccess* res = nullptr;
        for (auto const& access : get_mc_watched_accesses())
          if (access.actor == epoch.get_aid().c_val() && access.segment_end == epoch.get_clock().value() &&
              (res == nullptr || access.is_write == (type != smemory::MemOpType::Read)))
            res = &access;
        return res;
      };
      auto log_access = [&find_source](const std::string& line, Epoch epoch, smemory::MemOpType type) {
        const WatchedAccess* source = xbt_log_no_loc ? nullptr : find_source(epoch, type);
        if (source == nullptr)
          XBT_INFO("%s", line.c_str());
        else
          XBT_INFO("%s, at:\n%s", line.c_str(), source->backtrace.resolve().c_str());
      };

      const auto lines = odpor::describe_data_race(e, "path chunk");
      XBT_INFO("%s", lines[0].c_str());
      log_access(lines[1], e.first_mem_op_, e.first_mem_type_);
      log_access(lines[2], e.second_mem_op_, e.second_mem_type_);
      for (size_t i = 3; i < lines.size(); i++)
        XBT_INFO("%s", lines[i].c_str());
      if (not xbt_log_no_loc && get_mc_watch_addresses().empty() && get_mc_watch_blocks().empty()) {
        // Rerun this replay once, watching the racing location to show where each access was done. It goes through the
        // environment, which does not change the memory layout, unlike a command-line option. The location is given by
        // the blocks that held it when there are some: the memory layout may still change from one run to the next
        // (when the application is itself a model checker, its allocations depend on the processes that it starts).
        std::string watch;
        for (auto const& block : e.blocks_)
          if (block.allocation_rank != 0)
            watch += xbt::string_printf("%s%d:%u+%zu", watch.empty() ? "" : ",", block.allocator, block.allocation,
                                        block.offset);
        if (watch.empty()) // A global variable, or a block allocated before the observed execution
          watch = xbt::string_printf("%p", reinterpret_cast<void*>(e.location_));
        XBT_INFO("Replaying again, watching %s to see the source line of each access", watch.c_str());
        setenv(MC_ENV_WATCH, watch.c_str(), 1);
        std::vector<std::string> args;
        std::ifstream cmdline("/proc/self/cmdline");
        for (std::string arg; std::getline(cmdline, arg, '\0');)
          args.push_back(arg);
        std::vector<char*> argv;
        for (auto& arg : args)
          argv.push_back(arg.data());
        argv.push_back(nullptr);
        stop_transition_watchdog();
        execv("/proc/self/exe", argv.data());
        XBT_WARN("Could not replay again (%s): add --cfg=model-check/watch:%s to this command to see the source line "
                 "of each access",
                 strerror(errno), watch.c_str());
      }

      abort();
    }
#else
    if (not xbt_log_no_loc)
      XBT_INFO("(data races cannot be replayed when MC is not enabled, but that's OK if you don't have any race in "
               "your code)");
#endif

    simgrid::mc::execute_actors();
  }

  const auto& actor_list = engine->get_actor_list();
  if (actor_list.empty()) {
    XBT_INFO(
        "The replay of the trace is complete and no actor remains to be executed. The application is terminating.");
  } else if (std::ranges::none_of(actor_list, [](const auto& kv) { return mc::actor_is_enabled(kv.second); })) {
    XBT_INFO("The replay of the trace is complete. DEADLOCK detected.");
    engine->display_all_actor_status();
  } else {
    XBT_INFO("The replay of the trace is complete. The application could run further:");
    kernel::EngineImpl::get_instance()->display_all_actor_status();
  }
}

void simgrid::mc::RecordTrace::replay(const std::string& path_string)
{
  // The application received the options of simgrid-mc: spin the same way as during the exploration
  if (_sg_mc_spin_trylock)
    kernel::actor::SpinDetector::enable();
  simgrid::mc::processes_time.resize(kernel::actor::ActorImpl::get_maxpid());
  simgrid::mc::RecordTrace trace(path_string);
  trace.replay();
  for (auto* item : trace.transitions_)
    delete item;
  simgrid::mc::processes_time.clear();
}

simgrid::mc::RecordTrace::RecordTrace(const std::string& path_string)
{
  std::string data = "";
  // FIXME: once we are in C++20, use -  starts_with() instead of this trick
  if (path_string.rfind("FILE:", 0) != std::string::npos) {
    std::string filepath = path_string.substr(5);
    std::ifstream file(filepath);

    if (!file.is_open())
      throw std::invalid_argument("Could not open file " + filepath);

    std::getline(file, data);

  } else
    data = path_string;

  XBT_INFO("path=%s", data.c_str());
  if (data.empty())
    throw std::invalid_argument("Could not parse record path");

  const char* current = data.c_str();
  while (*current) {
    char* end;
    unsigned long aid = std::strtoul(current, &end, 10);
    if (end == current)
      throw std::invalid_argument("Could not parse record path");
    long times_considered = 0;
    if (*end == '/')
      times_considered = std::strtol(end + 1, &end, 10);
    unsigned long repeat = 1;
    if (*end == 'x') {
      repeat = std::strtoul(end + 1, &end, 10);
      if (repeat == 0)
        throw std::invalid_argument("Could not parse the repetition count of the record path");
    }
    for (unsigned long i = 0; i < repeat; i++)
      push_back(new simgrid::mc::Transition(simgrid::mc::Transition::Type::UNKNOWN, Aid(static_cast<unsigned>(aid)),
                                            static_cast<int>(times_considered)));

    // Find next chunk:
    end = std::strchr(end, ';');
    if (end == nullptr)
      break;
    else
      current = end + 1;
  }
}

std::string simgrid::mc::RecordTrace::to_string() const
{
  std::ostringstream stream;
  bool first = true;
  for (auto i = transitions_.begin(); i != transitions_.end();) {
    if (*i == nullptr) {
      ++i;
      continue;
    }
    const Aid aid   = (*i)->aid_;
    const int time  = (*i)->times_considered_;
    unsigned repeat = 0;
    for (; i != transitions_.end() && (*i == nullptr || ((*i)->aid_ == aid && (*i)->times_considered_ == time)); ++i)
      if (*i != nullptr)
        repeat++;
    if (not first)
      stream << ';';
    first = false;
    stream << static_cast<int>(aid.value());
    if (time > 0)
      stream << '/' << time;
    if (repeat > 1)
      stream << 'x' << repeat;
  }
  return stream.str();
}
} // namespace simgrid::mc
