/* Copyright (c) 2015-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/remote/AppSide.hpp"
#include "src/internal_config.h"
#include "src/kernel/EngineImpl.hpp"
#include "src/kernel/actor/ActorImpl.hpp"
#include "src/kernel/actor/SimcallObserver.hpp"
#include "src/mc/api/Strategy.hpp"
#include "src/mc/mc_base.hpp"
#include "src/mc/mc_config.hpp"
#include "src/mc/mc_environ.h"
#include "src/mc/mc_replay.hpp"
#include "src/mc/remote/CloneSnapshot.hpp"
#include "src/mc/remote/mc_protocol.h"
#include "src/mc/smemory/runtime/smemory_observer.h"
#include "src/sthread/sthread.h"
#include "src/xbt/coverage.h"
#include "xbt/asserts.h"
#include "xbt/log.h"
#include "xbt/random.hpp"
#include "xbt/str.h"
#include "xbt/sysdep.h"
#include <simgrid/modelchecker.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <cinttypes>
#include <cstddef>
#include <cstdio> // setvbuf
#include <cstdlib>
#include <dirent.h>
#include <fstream>
#include <memory>
#include <numeric>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>

#ifdef __linux__
#include <sys/prctl.h>
#endif
#if HAVE_SMPI
#include "src/smpi/include/private.hpp"
#endif
#if HAVE_MALLOPT
#include <malloc.h>
#endif

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_client, mc, "MC client logic");
XBT_LOG_EXTERNAL_CATEGORY(mc_global);

namespace simgrid::mc {

std::unique_ptr<AppSide> AppSide::instance_;

AppSide* AppSide::get()
{
  // Only initialize the MC world once
  if (instance_ != nullptr)
    return instance_.get();

  if (std::getenv(MC_ENV_SOCKET_FD) == nullptr) // We are not in MC mode: don't initialize the MC world
    return nullptr;

  XBT_DEBUG("Initialize the MC world.");

#ifdef __linux__
  // Do not outlive the checker. This is set here, as the checker runs no code of ours between the fork and the exec of
  // the application. If the checker died before this point, the application stops anyway on the closed socket.
  xbt_assert(prctl(PR_SET_PDEATHSIG, SIGHUP) == 0, "Could not PR_SET_PDEATHSIG");
#endif

  simgrid::mc::set_model_checking_mode(ModelCheckingMode::APP_SIDE);
  // Not inherited by the processes of the application, which may run a checker of their own
  if (std::getenv(MC_ENV_SPIN_TRYLOCK) != nullptr) {
    simgrid::kernel::actor::SpinDetector::enable();
    unsetenv(MC_ENV_SPIN_TRYLOCK);
  }

  setvbuf(stdout, nullptr, _IOLBF, 0);

  // Fetch socket from MC_ENV_SOCKET_FD:
  const char* fd_env = std::getenv(MC_ENV_SOCKET_FD);
  auto fd            = static_cast<int>(xbt_str_parse_int(fd_env, "Not a number in variable '" MC_ENV_SOCKET_FD "'"));
  XBT_DEBUG("Model-checked application found socket FD %i", fd);
  if (const char* timeout = std::getenv(MC_ENV_TRANSITION_TIMEOUT))
    simgrid::config::set_value(
        "model-check/transition-timeout",
        static_cast<int>(xbt_str_parse_int(timeout, "Not a number in variable '" MC_ENV_TRANSITION_TIMEOUT "'")));

  instance_ = std::make_unique<simgrid::mc::AppSide>(fd);

  if (_sg_mc_restart != "exec") {
    // If we plan to fork, remove the SIGINT handler that would get messed up by all the forked childs
    std::signal(SIGINT, SIG_DFL);

#if HAVE_MALLOPT
    // Configure malloc to try to reduce the amount of page creations
    mallopt(M_MMAP_THRESHOLD, 64 * 1024 * 1024); // Don't use mmap for block smaller than 64M (default is 128k)
    // This is rather radical to prefer brk() over mmap, but our applications are meant to be rather short-lived (so
    // heap fragmentation is less of a problem), and our benchmarks show that zeroing mmap'ed pages is our performance
    // killer
#endif
  }

  instance_->handle_messages();
  return instance_.get();
}

void AppSide::handle_display_deadlock()
{
  XBT_CINFO(mc_global, "**************************");
  XBT_CINFO(mc_global, "*** DEADLOCK DETECTED ***");
  XBT_CINFO(mc_global, "**************************");
  kernel::EngineImpl::get_instance()->display_all_actor_status();
  // The checker waits for this answer to display its own information after ours
  xbt_assert(channel_.send(MessageType::DISPLAY_DEADLOCK_REPLY) == 0, "Could not send response: %s", strerror(errno));
}

void AppSide::send_executed_transition(kernel::actor::ActorImpl* actor, bool want_transition)
{
  s_mc_message_simcall_execute_answer_t answer;
  memset(&answer, 0, sizeof(s_mc_message_simcall_execute_answer_t));
  answer.type = MessageType::SIMCALL_EXECUTE_REPLY;
  answer.aid  = static_cast<unsigned char>(actor->get_pid());
  channel_.pack(answer);

  if (want_transition) {
    XBT_DEBUG("Serialize a %s", actor->simcall_.observer_->to_string().c_str());
    actor->simcall_.observer_->serialize(channel_);
    actor->get_memory_trace()->serialize(channel_);
    actor->get_memory_trace()->clear(); // The next segment of the actor starts
    XBT_VERB("send SIMCALL_EXECUTE_REPLY(%s:%ld) with a transition", actor->get_cname(), actor->get_pid());
  } else
    XBT_VERB("send SIMCALL_EXECUTE_REPLY(%s:%ld) with no transition inside", actor->get_cname(), actor->get_pid());

  xbt_assert(channel_.send() == 0, "Could not send response: %s", strerror(errno));
}

void AppSide::handle_simcall_execute(const s_mc_message_simcall_execute_t* message)
{
  kernel::actor::ActorImpl* actor = kernel::EngineImpl::get_instance()->get_actor_by_pid(message->aid_);
  xbt_assert(actor != nullptr, "Invalid pid %d", message->aid_);
  xbt_assert(actor->simcall_.observer_ == nullptr
                 ? actor->simcall_.call_ != kernel::actor::Simcall::Type::NONE
                 : actor->simcall_.observer_->is_enabled(),
             "Please, model-checker, don't execute disabled transitions. You tried to execute %s which is disabled",
             actor->simcall_.observer_ == nullptr ? "no observer" : actor->simcall_.observer_->to_string().c_str());

  actor->simcall_handle(message->times_considered_);
  // Return a serialized observer, to build a Transition on Checker side. It must be sent before running the
  // application, which may crash
  send_executed_transition(actor, message->want_transition);

  simgrid::mc::execute_actors();
  xbt_assert(channel_.send(MessageType::WAITING) == 0, "Could not send WAITING message to model-checker: %s",
             strerror(errno));
}

void AppSide::handle_replay(const s_mc_message_replay_t* msg)
{
  XBT_DEBUG("Starting to handle the replay");
  const auto replay_size               = static_cast<unsigned int>(msg->length);
  const bool then_one_way              = msg->then_one_way;
  const s_mc_message_one_way_t one_way = msg->one_way; // msg does not survive the reception of other data
  if (msg->debug)
    simgrid_mc_replay_show_backtraces = true;
  if (msg->watch != 0) {
    XBT_INFO("Watching %p (%s)", reinterpret_cast<void*>(msg->watch), msg->debug ? "debug enabled" : "no debug");
    add_mc_watch_address(msg->watch);
  }

  auto [more_aid, aids] = channel_.receive(sizeof(Aid::storage_type) * replay_size);
  if (not more_aid)
    ::_Exit(0); // Nobody's listening to that process anymore => exit as quickly as possible.

  auto [more_times, times] = channel_.receive(sizeof(time_considered_t) * replay_size);
  if (not more_times)
    ::_Exit(0); // Nobody's listening to that process anymore => exit as quickly as possible.

  // The memory accesses of the transitions of the first part. This process may not do the same accesses as the one that
  // first executed them, for instance if its memory layout differs, so they are sent back. Each trace is packed as soon
  // as its transition is replayed, which also flushes the channel when it is full: the checker reads them while the
  // replay goes on, and the trace of the actor keeps its capacity for the next transition instead of being moved away.
  // Then come the locations of their atomic operations (a default one for the other transitions), which the checker
  // compares to the first execution.
  std::vector<smemory::Location> atomics;
  XBT_DEBUG("Going to replay %u transitions", replay_size - 1);
  unsigned i = 0;
  for (; i < replay_size; i++) {
    auto aid              = ((Aid::storage_type*)aids)[i];
    auto times_considered = ((time_considered_t*)times)[i];

    // The -1 value is used to indicate the part requiring transition and status
    if (aid == static_cast<Aid::storage_type>(-1) and
        (int) times_considered == (mc::static_config::max_time_considered - 1))
      break;
    xbt_assert(aid != static_cast<Aid::storage_type>(-1),
               "The time_considered array reached an end but not the AID one. Please fix me.");
    xbt_assert((int)times_considered != (int)(static_cast<int>(mc::static_config::max_time_considered) - 1),
               "The AID arrays reached an end (last value: %d -- invalid is %d) but not the time_considered one, which "
               "last value is %u == %u. Please fix me.",
               (int)aid, (int)static_cast<Aid::storage_type>(-1), static_cast<unsigned>(times_considered),
               static_cast<unsigned>(mc::static_config::max_time_considered - 1));

    XBT_VERB("MC asked to replay %d(nb_times=%d)", aid, times_considered);
    kernel::actor::ActorImpl* actor = kernel::EngineImpl::get_instance()->get_actor_by_pid(aid);
    xbt_assert(actor != nullptr, "Invalid pid %d at depth %u of replay", aid, i);
    xbt_assert(actor->simcall_.observer_ == nullptr
                   ? actor->simcall_.call_ != kernel::actor::Simcall::Type::NONE
                   : actor->simcall_.observer_->is_enabled(),
               "Please, model-checker, don't execute disabled transitions. You tried to execute %s which is disabled",
               actor->simcall_.observer_ == nullptr ? "no observer"
                                                    : actor->simcall_.observer_->to_string().c_str());

    if (msg->debug) {
      XBT_INFO("***********************************************************************************");
      XBT_INFO("* Path chunk #%u '%d/%i' Actor %s: %s", i, aid, times_considered, actor->get_cname(),
               actor->simcall_.observer_->to_string().c_str());
      XBT_INFO("***********************************************************************************");
    }

    const auto* atomic = dynamic_cast<const kernel::actor::AtomicSimcall*>(actor->simcall_.observer_);
    atomics.push_back(atomic == nullptr ? smemory::Location() : atomic->get_location());
    actor->simcall_handle(times_considered);
    actor->get_memory_trace()->serialize(channel_);
    actor->get_memory_trace()->clear();
    simgrid::mc::execute_actors();
  }
  i++;
  if (not atomics.empty()) {
    // One by one, as a long replay has more of them than the buffer of the channel can hold
    for (const auto& location : atomics)
      channel_.pack(location);
    xbt_assert(channel_.send() == 0, "Could not send the memory traces of the replay to model-checker: %s",
               strerror(errno));
  }
  XBT_DEBUG("Now going to ask for actor status for the next %u transitions", replay_size - i - 1);
  if (i >= replay_size && not then_one_way)
    // Say the server that the replay is over and that it should proceed
    channel_.pack(s_mc_message_t{MessageType::WAITING});

  // else, the actor status will tell when the replay is over
  for (; i < replay_size; i++) {
    aid_t aid            = ((Aid::storage_type*)aids)[i];
    int times_considered = ((time_considered_t*)times)[i];

    XBT_VERB("MC asked to replay %ld(nb_times=%d)", aid, times_considered);
    kernel::actor::ActorImpl* actor = kernel::EngineImpl::get_instance()->get_actor_by_pid(aid);
    xbt_assert(actor != nullptr, "Invalid pid %ld", aid);
    if (i == replay_size - 1 && not mc::actor_is_enabled(actor)) {
      // The reversible races are over-approximated: the last transition that they lead to may be disabled. The checker
      // sees it in the previous actor status, and does not explore that transition.
      channel_.pack(s_mc_message_t{MessageType::WAITING});
      xbt_assert(channel_.send() == 0, "Could not send the end of the replay to model-checker: %s", strerror(errno));
      return;
    }
    xbt_assert(actor->simcall_.observer_ == nullptr
                   ? actor->simcall_.call_ != simgrid::kernel::actor::Simcall::Type::NONE
                   : actor->simcall_.observer_->is_enabled(),
               "Please, model-checker, don't execute disabled transitions. You tried to execute %s which is disabled",
               actor->simcall_.observer_ == nullptr ? "no observer"
                                                    : actor->simcall_.observer_->to_string().c_str());

    actor->simcall_handle(times_considered);
    // The checker is asking for this message specifically to update the incoming
    // transition, so let's sent it with 'true'. As in handle_one_way(), this also sends the previous actor status.
    send_executed_transition(actor, true);

    simgrid::mc::execute_actors();
    pack_actor_status(one_way.want_transitions);
  }

  if (then_one_way) // This also sends the last actor status
    handle_one_way(&one_way);
  else
    xbt_assert(channel_.send() == 0, "Could not send the end of the replay to model-checker: %s", strerror(errno));
}

void AppSide::handle_one_way(const s_mc_message_one_way_t* msg)
{
  auto* engine                   = kernel::EngineImpl::get_instance();
  bool is_random                 = msg->is_random;
  if (static bool initialized_random = false; not initialized_random and is_random) {
    xbt::random::set_mersenne_seed(msg->random_seed);
    initialized_random = true;
  }

  // With pct, the choices follow the priorities, as the checker would make them from the same state (see Strategy.hpp)
  const bool is_pct = msg->is_pct;
  mc::pct::Params pct_params{msg->pct.seed, msg->pct.bug_depth, msg->pct.steps};
  unsigned long depth = msg->pct.state_depth;
  mc::pct::Lowered lowered;
  for (unsigned i = 0; i < msg->pct.lowered_count; i++)
    lowered.emplace_back(mc::Aid(msg->pct.lowered_aid[i]), msg->pct.lowered_priority[i]);

  std::vector<aid_t> fireables;
  for (auto const& [aid, actor] : engine->get_actor_list())
    if (mc::actor_is_enabled(actor))
      fireables.emplace_back(aid);
  if (not is_random)
    std::ranges::sort(fireables);
  while (not fireables.empty()) {
    XBT_DEBUG("App<%d> is now going one way! There are %zu actors to run here", getpid(), fireables.size());

    unsigned long chosen = 0; // The first aid since fireables is sorted, unless random
    if (is_random) {
      chosen = xbt::random::uniform_int(0, static_cast<int>(fireables.size() - 1));
    } else if (is_pct) { // The highest priority, the smallest aid on ties as in the checker
      unsigned long best = 0;
      for (unsigned long i = 0; i < fireables.size(); i++)
        if (auto prio =
                mc::pct::priority(mc::Aid(static_cast<unsigned long>(fireables[i])), lowered, pct_params, depth);
            i == 0 || prio > best) {
          chosen = i;
          best   = prio;
        }
    }

    XBT_DEBUG("Picked actor %ld to run", fireables[chosen]);
    aid_t chosen_aid = engine->get_actor_by_pid(fireables[chosen])->get_pid();

    kernel::actor::ActorImpl* actor = kernel::EngineImpl::get_instance()->get_actor_by_pid(chosen_aid);
    xbt_assert(actor != nullptr, "Invalid pid %ld", chosen_aid);
    xbt_assert(actor->simcall_.observer_ == nullptr
                   ? actor->simcall_.call_ != simgrid::kernel::actor::Simcall::Type::NONE
                   : actor->simcall_.observer_->is_enabled(),
               "Please, model-checker, don't execute disabled transitions. You tried to execute %s which is disabled",
               actor->simcall_.observer_ == nullptr ? "no observer"
                                                    : actor->simcall_.observer_->to_string().c_str());

    // Since the AppSide is allowed to decide what to pick, this means this is the first time we come here
    // hence, let's play the transition with considered_times = 0
    actor->simcall_handle(0);
    if (is_pct)
      mc::pct::lower(lowered, ++depth, mc::Aid(static_cast<unsigned long>(chosen_aid)), pct_params);

    // This also sends the actor status packed by the previous iteration: nothing may remain unsent while the
    // application runs, as it may crash
    send_executed_transition(actor, true);
    // Make a step in the app
    simgrid::mc::execute_actors(); // May raise assertion errors, every packed data must be send before this.

    // Sent along with the next transition, so that the checker is only woken up once per transition
    pack_actor_status(msg->want_transitions);

    // re-compute the fireables actor so we can move on
    fireables.clear();
    for (auto const& [aid, cur_actor] : engine->get_actor_list())
      if (mc::actor_is_enabled(cur_actor))
        fireables.emplace_back(aid);
    if (not is_random)
      std::ranges::sort(fireables);
  }
  XBT_DEBUG("I've finished guys! What do I do now ?");

  channel_.pack(s_mc_message_t{MessageType::WAITING});
  xbt_assert(channel_.send() == 0, "Could not send the last actor status and WAITING to model-checker: %s",
             strerror(errno));
}

[[noreturn]] void AppSide::handle_finalize(const s_mc_message_int_t* msg)
{
  bool terminate_asap = msg->value;
  XBT_DEBUG("Finalize (terminate = %d)", (int)terminate_asap);
  if (not terminate_asap) {
    if (XBT_LOG_ISENABLED(mc_client, xbt_log_priority_debug))
      kernel::EngineImpl::get_instance()->display_all_actor_status();
#if HAVE_SMPI
    XBT_DEBUG("Smpi_enabled: %d", SMPI_is_inited());
    if (SMPI_is_inited())
      SMPI_finalize();
#endif
  }
  coverage_checkpoint();
  xbt_assert(channel_.send(MessageType::FINALIZE_REPLY) == 0, "Could not answer to FINALIZE: %s", strerror(errno));
  std::fflush(stdout);
  ::_Exit(0);
}
void AppSide::handle_fork(const s_mc_message_fork_t* msg)
{
  static bool first_time = true;
  if (first_time && std::strcmp(simgrid::s4u::Engine::get_instance()->get_context_factory_name(), "thread") == 0) {
    s_mc_message_int_t answer = {.type = MessageType::FORK_REPLY, .value = 0};
    xbt_assert(channel_.send(answer) == 0, "Could not send failure as a response to FORK: %s", strerror(errno));

    xbt_die("The SimGrid model-checker cannot handle the threaded context factory because it relies on forking the "
            "application, which is not possible with multi-threaded applications. Please remove the "
            "--cfg=contexts/factory:thread parameter to the application, or add --cfg=model-check/restart:exec to "
            "simgrid-mc. The second option results in slightly slower explorations, but it is the only option when "
            "verifying programs that mandate threads (such as Python and Java).");
    // See also commit c2c077dc7edb4a4217610dbaf675f414cbf6f09f for the reason why Python needs threads
  }
  first_time = false;

  /* Reap our dead clones, saving their status for later use in AppSide::handle_wait_child(). The other children are the
   * ones of the application, which must find them when it waits for them. */
  for (auto it = clones_.begin(); it != clones_.end();) {
    int status;
    if (waitpid(*it, &status, WNOHANG) == *it) {
      child_statuses_[*it] = status;
      it                   = clones_.erase(it);
    } else
      ++it;
  }

  /* A clone would not inherit the children of the application, dead or alive: it could not wait for them */
  if (has_foreign_children()) {
    s_mc_message_int_t answer = {.type = MessageType::FORK_REPLY, .value = MC_FORK_REFUSED};
    xbt_assert(channel_.send(answer) == 0, "Could not refuse to FORK: %s", strerror(errno));
    return;
  }

  bool snapshot = msg->snapshot; // msg does not survive the reception of other data
  int pid       = fork();
  xbt_assert(pid >= 0, "Could not fork application sub-process: %s.", strerror(errno));

  if (pid == 0) { // Child
    clones_.clear(); // The clones of our parent are not ours
    child_statuses_.clear();
    start_transition_watchdog();
    int sock = socket(AF_UNIX, SOCK_STREAM, 0);

    struct sockaddr_un addr = {};
    addr.sun_family         = AF_UNIX;
    std::copy_n(begin(msg->socket_name), MC_SOCKET_NAME_LEN, addr.sun_path);

    xbt_assert(connect(sock, (struct sockaddr*)&addr, sizeof addr) >= 0, "Cannot connect to Checker on %c%s: %s.",
               (addr.sun_path[0] ? addr.sun_path[0] : '@'), addr.sun_path + 1, strerror(errno));

    channel_.reset_socket(sock);

    s_mc_message_int_t answer = {};
    answer.type               = MessageType::FORK_REPLY;
    answer.value              = getpid();
    xbt_assert(channel_.send(answer) == 0, "Could not send response to FORK: %s", strerror(errno));
    // The state to which handle_restart() brings this clone back: the message loop, right after its fork. SMPI needs
    // SMPI_finalize() at the end of each trace, so it cannot restart.
#if HAVE_SMPI
    if (SMPI_is_inited())
      snapshot = false;
#endif
    if (snapshot && not CloneSnapshot::take())
      XBT_VERB("Could not save the memory of this clone: it will not restart in place");
  } else {
    XBT_VERB("App %d forks subprocess %d.", getpid(), pid);
    clones_.insert(pid);
    s_mc_message_int_t answer = {.type = MessageType::FORK_REPLY, .value = static_cast<uint64_t>(pid)};
    xbt_assert(channel_.send(answer) == 0, "Could not send response to FORK: %s", strerror(errno));
  }
}

bool AppSide::has_foreign_children() const
{
  // The paths are built in fixed buffers, as in CheckerSide::get_foreign_children()
  std::array<char, 64> path;
  DIR* tasks = opendir("/proc/self/task");
  if (tasks == nullptr) // Without /proc (not on Linux), no child is seen
    return false;
  bool found = false;
  while (const dirent* task = readdir(tasks)) {
    if (task->d_name[0] == '.')
      continue;
    snprintf(path.data(), path.size(), "/proc/self/task/%s/children", task->d_name);
    std::ifstream file(path.data());
    for (int child; file >> child;)
      if (not clones_.contains(child))
        found = true;
  }
  closedir(tasks);
  return found;
}

void AppSide::handle_restart(const s_mc_message_int_t* msg)
{
  const bool ok             = CloneSnapshot::can_restore();
  s_mc_message_int_t answer = {.type = MessageType::RESTART_REPLY, .value = ok};
  if (not ok) { // Finalize instead, as asked by the value of the message (the same as for FINALIZE)
    xbt_assert(channel_.send(answer) == 0, "Could not refuse to RESTART: %s", strerror(errno));
    s_mc_message_int_t finalize = {.type = MessageType::FINALIZE, .value = msg->value};
    handle_finalize(&finalize);
  }
  std::fflush(nullptr); // Keep the output of the trace, which the restore would drop from the buffers
  coverage_checkpoint();
  // The restore cannot fail anymore: answer first, so that the checker goes on while this clone restores its memory.
  // The answer is on the stack, which the restore does not change, and the next messages wait in the socket.
  xbt_assert(channel_.send(answer) == 0, "Could not answer to RESTART: %s", strerror(errno));
  stop_transition_watchdog();
  CloneSnapshot::restore(); // Back in the message loop of the clone, right after its fork
  start_transition_watchdog();
}

void AppSide::handle_wait_child(const s_mc_message_int_t* msg)
{
  int status;
  errno = 0;
  if (auto search = child_statuses_.find(static_cast<int>(msg->value)); search != child_statuses_.end()) {
    status = search->second;
    child_statuses_.erase(search); // We only need this info once
  } else {
    waitpid(static_cast<int>(msg->value), &status, 0);
    clones_.erase(static_cast<int>(msg->value));
  }
  xbt_assert(errno == 0, "Cannot wait on behalf of the checker: %s.", strerror(errno));

  s_mc_message_int_t answer = {};
  answer.type               = MessageType::WAIT_CHILD_REPLY;
  answer.value              = status;
  xbt_assert(channel_.send(answer) == 0, "Could not send response to WAIT_CHILD: %s", strerror(errno));
}

void AppSide::pack_actor_status(bool want_transitions)
{
  auto const& actor_list = kernel::EngineImpl::get_instance()->get_actor_list();
  XBT_DEBUG("Serialize the actors to answer ACTORS_STATUS from the checker. %zu actors to go.", actor_list.size());

  struct s_mc_message_actors_status_answer_t answer = {};
  answer.type                                       = MessageType::ACTORS_STATUS_REPLY_COUNT;
  xbt_assert(actor_list.size() < mc::static_config::max_threads - 1, // -1 because of INVALID_AID consuming a value
             "The applications has more than %d actors, which is the maximum amount of actors supported by the "
             "model-checker. Modify src/mc/smemory/smemory_config.hpp to increase this limit if you want, but be "
             "warned that this will slow down the exploration. Such app is probably too big for MC anyway.",
             mc::static_config::max_threads - 1);
  answer.count                                      = static_cast<int>(actor_list.size());

  channel_.pack(answer);
  XBT_DEBUG("Pack ACTORS_STATUS_REPLY with count %d", answer.count);

  if (answer.count > 0) {
    size_t status_size = actor_list.size() * sizeof(s_mc_message_actors_status_one_t);
    auto* status       = (s_mc_message_actors_status_one_t*)alloca(status_size);
    memset(status, 0, status_size);

    int i = 0;
    for (auto const& [aid, actor] : actor_list) {
      xbt_assert(actor);
      xbt_assert(actor->simcall_.observer_, "simcall %s in actor %s has no observer.", actor->simcall_.get_cname(),
                 actor->get_cname());
      status[i].type           = MessageType::ACTORS_STATUS_REPLY_TRANSITION;
      status[i].aid            = static_cast<unsigned char>(aid);
      status[i].enabled        = mc::actor_is_enabled(actor);
      status[i].max_considered = actor->simcall_.observer_->get_max_consider();
      i++;
    }

    channel_.pack(status, status_size);

    if (want_transitions) {
      // Serialize each transition to describe what each actor is doing
      XBT_DEBUG("pack the transitions");
      for (int actor_idx = 0; actor_idx < answer.count; actor_idx++) {
        const auto& cur_actor    = actor_list.at(status[actor_idx].aid);
        const int max_considered = status[actor_idx].max_considered;

        for (int times_considered = 0; times_considered < max_considered; times_considered++) {
          cur_actor->simcall_.observer_->prepare(times_considered);
          cur_actor->simcall_.observer_->serialize(channel_);
        }
        // NOTE: We do NOT need to reset `times_considered` for each actor's
        // simcall observer here to the "original" value (i.e. the value BEFORE
        // multiple prepare() calls were made for serialization purposes) since
        // each SIMCALL_EXECUTE provides a `times_considered` to be used to prepare
        // the transition before execution.
      }
    } else {
      XBT_DEBUG("Do not pack the transitions: the checker don't want them");
    }
  }
}

void AppSide::handle_actors_status(const s_mc_message_actors_status_t* msg)
{
  pack_actor_status(msg->want_transitions_);
  xbt_assert(channel_.send() == 0, "Could not send ACTORS_STATUS_REPLY: %s", strerror(errno));
}

void AppSide::handle_actors_maxpid()
{
  s_mc_message_int_t answer = {};
  answer.type               = MessageType::ACTORS_MAXPID_REPLY;
  answer.value              = kernel::actor::ActorImpl::get_maxpid();
  xbt_assert(channel_.send(answer) == 0, "Could not send response: %s", strerror(errno));
}

void AppSide::handle_messages()
{
  while (true) { // Until we get a CONTINUE message
    XBT_DEBUG("Waiting messages from the model-checker");

    auto [more_data, msg_type] = channel_.peek_message_type();

    if (not more_data) {
      XBT_DEBUG("Socket closed on the Checker side, bailing out.");
      ::_Exit(0); // Nobody's listening to that process anymore => exit as quickly as possible.
    }
    XBT_DEBUG("Got a %s message from the model-checker", to_c_str(msg_type));

    std::pair<bool, void*> received;
    switch (msg_type) {
      using enum MessageType;
      case CONTINUE:
        received = channel_.receive(sizeof(s_mc_message_t));
        return;

      case DISPLAY_DEADLOCK:
        received = channel_.receive(sizeof(s_mc_message_t));
        handle_display_deadlock();
        break;

      case SIMCALL_EXECUTE:
        received = channel_.receive(sizeof(s_mc_message_simcall_execute_t));
        handle_simcall_execute((s_mc_message_simcall_execute_t*)received.second);
        break;

      case REPLAY:
        received = channel_.receive(sizeof(s_mc_message_replay_t));
        handle_replay((s_mc_message_replay_t*)received.second);
        break;

      case GO_ONE_WAY:
        received = channel_.receive(sizeof(s_mc_message_one_way_t));
        handle_one_way((s_mc_message_one_way_t*)received.second);
        break;

      case FINALIZE:
        received = channel_.receive(sizeof(s_mc_message_int_t));
        handle_finalize((s_mc_message_int_t*)received.second);
        break;

      case FORK:
        received = channel_.receive(sizeof(s_mc_message_fork_t));
        handle_fork((s_mc_message_fork_t*)received.second);
        break;

      case RESTART:
        received = channel_.receive(sizeof(s_mc_message_int_t));
        handle_restart((s_mc_message_int_t*)received.second);
        break;

      case WAIT_CHILD:
        received = channel_.receive(sizeof(s_mc_message_int_t));
        handle_wait_child((s_mc_message_int_t*)received.second);
        break;

      case ACTORS_STATUS:
        received = channel_.receive(sizeof(s_mc_message_actors_status_t));
        handle_actors_status((s_mc_message_actors_status_t*)received.second);
        break;

      case ACTORS_MAXPID:
        received = channel_.receive(sizeof(s_mc_message_t));
        handle_actors_maxpid();
        break;

      default:
        xbt_die("Received unexpected message %s (%i)", to_c_str(msg_type), static_cast<int>(msg_type));
        break;
    }
  }
}

void AppSide::main_loop()
{
  simgrid::mc::processes_time.resize(simgrid::kernel::actor::ActorImpl::get_maxpid());

  sthread_disable();
  coverage_checkpoint();
  sthread_enable();

  start_transition_watchdog();
  simgrid::mc::execute_actors();
  xbt_assert(channel_.send(MessageType::WAITING) == 0, "Could not send WAITING message to model-checker: %s",
             strerror(errno));
  this->handle_messages();
  THROW_IMPOSSIBLE; // The checker only sends CONTINUE once, to start the application
}

void AppSide::report_assertion_failure()
{
  xbt_assert(channel_.send(MessageType::ASSERTION_FAILED) == 0, "Could not send assertion to model-checker: %s",
             strerror(errno));
  this->handle_messages();
}

} // namespace simgrid::mc
