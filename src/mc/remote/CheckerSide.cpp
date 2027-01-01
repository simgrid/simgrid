/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/remote/CheckerSide.hpp"
#include "simgrid/Exception.hpp"
#include "src/mc/api/Aid.hpp"
#include "src/mc/api/Strategy.hpp"
#include "src/mc/explo/Exploration.hpp"
#include "src/mc/mc_config.hpp"
#include "src/mc/mc_environ.h"
#include "src/mc/remote/Channel.hpp"
#include "src/mc/remote/mc_protocol.h"
#include "xbt/asserts.h"
#include "xbt/config.hpp"
#include "xbt/log.h"
#include "xbt/system_error.hpp"

#include <array>
#include <atomic>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <unistd.h>
#include <utility>

#ifdef __linux__
#include <spawn.h>
#include <sys/sysinfo.h>
#endif

#include <boost/tokenizer.hpp>
#include <csignal>
#include <dirent.h>
#include <fcntl.h>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>

#ifdef __linux__
extern char** environ; // The environment of the checker, passed to the application with a few additions
#endif

#ifdef __linux__
#define WAITPID_CHECKED_FLAGS __WALL
#else
#define WAITPID_CHECKED_FLAGS 0
#endif

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_checkerside, mc, "MC communication with the application");

static simgrid::config::Flag<std::string> _sg_mc_setenv{
    "model-check/setenv", "Extra environment variables to pass to the child process (ex: 'AZE=aze;QWE=qwe').", "",
    [](std::string_view value) {
      xbt_assert(value.empty() || value.find('=', 0) != std::string_view::npos,
                 "The 'model-check/setenv' parameter must be like 'AZE=aze', but it does not contain an equal sign.");
    }};

namespace simgrid::mc {

std::atomic_uint32_t CheckerSide::count_ = 0;
std::unordered_set<pid_t> CheckerSide::app_pids_;
std::mutex CheckerSide::app_pids_mutex_;

/* The variables that the application needs in its environment, in addition to the ones of the checker. On startup,
 * EngineImpl::initialize() calls simgrid::mc::AppSide::get(), which checks whether the MC_ENV_SOCKET_FD env variable is
 * set. If so, MC mode is assumed, and the client is setup from its side. */
static std::vector<std::pair<std::string, std::string>> get_application_env(int app_socket)
{
  std::vector<std::pair<std::string, std::string>> vars = {
      {MC_ENV_SOCKET_FD, std::to_string(app_socket)},
      {MC_ENV_TRANSITION_TIMEOUT, std::to_string(_sg_mc_transition_timeout.get())}};

  // Resolve all symbols when the application starts, as each fork would otherwise resolve again the ones that it uses.
  // Without forks, each application only runs one trace, so the lazy binding remains cheaper.
  // Use --cfg=model-check/setenv:LD_BIND_NOW= if you ever need to override this
  if (_sg_mc_restart != "exec")
    vars.emplace_back("LD_BIND_NOW", "1");

  /* Setup the tokenizer that parses the cfg:model-check/setenv parameter */
  using Tokenizer = boost::tokenizer<boost::char_separator<char>>;
  boost::char_separator<char> semicol_sep(";");
  Tokenizer token_vars(_sg_mc_setenv.get(), semicol_sep); /* Iterate over all FOO=foo parts */
  for (const auto& token : token_vars) {
    size_t equal = token.find('='); // The value may contain other equal signs (e.g. STHREAD_ARGS=--cfg=a:b)
    xbt_assert(equal != std::string::npos && equal > 0,
               "Parse error on 'model-check/setenv' value %s. Does it contain an equal sign?", token.c_str());
    XBT_VERB("setenv '%s'='%s'", token.substr(0, equal).c_str(), token.substr(equal + 1).c_str());
    vars.emplace_back(token.substr(0, equal), token.substr(equal + 1));
  }

  if (_sg_mc_spin_trylock)
    vars.emplace_back(MC_ENV_SPIN_TRYLOCK, "1");

  // The application watches the same addresses as the checker
  if (auto watch = simgrid::config::get_value<std::string>("model-check/watch"); not watch.empty())
    vars.emplace_back(MC_ENV_WATCH, watch);
  return vars;
}

// Returns the position of the application in the command line, after the options of the checker
static int get_application_position(const std::vector<char*>& args)
{
  int i = 1;
  while (args[i] != nullptr && args[i][0] == '-')
    i++;

  xbt_assert(args[i] != nullptr,
             "Unable to find a binary to exec on the command line. Did you only pass config flags?");

  if (XBT_LOG_ISENABLED(mc_checkerside, xbt_log_priority_verbose)) {
    std::string cmdline;
    for (int j = i; args[j] != nullptr; j++) {
      cmdline += args[j];
      cmdline += " ";
    }
    char* preload = getenv("LD_PRELOAD");
    XBT_VERB("Start process %s (LD_PRELOAD=%s)", cmdline.c_str(), preload);
  }
  return i;
}

XBT_ATTRIB_NORETURN static void die_on_exec_failure(const char* binary, int err)
{
  XBT_CRITICAL("The model-checked process failed to exec(%s): %s.\n"
               "        Make sure that your binary exists on disk and is executable.",
               binary, strerror(err));
  if (strchr(binary, '=') != nullptr)
    XBT_CRITICAL("If you want to pass environment variables to the application, please use --cfg=model-check/setenv:%s",
                 binary);
  xbt_die("Aborting now.");
}

#ifdef __linux__
/* Starts the application with posix_spawnp(), which uses vfork() on Linux: the child shares the memory of the checker
 * until it executes the application, so starting it does not copy the page tables of the checker, nor makes its pages
 * copy-on-write. Everything is thus prepared here, as no code of ours can run in the child before its exec().
 * Other systems keep fork() (run_child_process below): for instance, a shared library cannot read environ on macOS. */
static pid_t spawn_application(int app_socket, int checker_socket, const std::vector<char*>& args)
{
  std::vector<std::string> env;
  for (char** var = environ; *var != nullptr; var++)
    env.emplace_back(*var);
  for (auto const& [name, value] : get_application_env(app_socket)) {
    std::erase_if(env, [&name](std::string_view var) { return var.starts_with(name + "="); });
    env.push_back(name + "=" + value);
  }
  std::vector<char*> envp;
  for (auto& var : env)
    envp.push_back(var.data());
  envp.push_back(nullptr);

  int i = get_application_position(args);

  // The child closes the socket of the checker, unblocks all signals, and resets the ones that may have been
  // intercepted within McSimGrid
  posix_spawn_file_actions_t actions;
  posix_spawn_file_actions_init(&actions);
  posix_spawn_file_actions_addclose(&actions, checker_socket);
  posix_spawnattr_t attr;
  posix_spawnattr_init(&attr);
  sigset_t mask;
  sigemptyset(&mask);
  posix_spawnattr_setsigmask(&attr, &mask);
  sigset_t defaults;
  sigemptyset(&defaults);
  sigaddset(&defaults, SIGINT);
  sigaddset(&defaults, SIGSEGV);
  sigaddset(&defaults, SIGBUS);
  posix_spawnattr_setsigdefault(&attr, &defaults);
  posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);

  pid_t pid;
  int err = posix_spawnp(&pid, args[i], &actions, &attr, args.data() + i, envp.data());
  posix_spawn_file_actions_destroy(&actions);
  posix_spawnattr_destroy(&attr);
  if (err != 0)
    die_on_exec_failure(args[i], err);
  return pid;
}
#else
// Runs in the forked child, until the exec() of the application
XBT_ATTRIB_NORETURN static void run_child_process(int socket, const std::vector<char*>& args)
{
  for (auto const& [name, value] : get_application_env(socket))
    setenv(name.c_str(), value.c_str(), 1);

  /* Resets the signals that may have been intercepted within McSimGrid. MacOSX does not reset it upon fork()? */
  std::signal(SIGINT, SIG_DFL);
  std::signal(SIGSEGV, SIG_DFL);
  std::signal(SIGBUS, SIG_DFL);

  int i = get_application_position(args);
  execvp(args[i], args.data() + i);
  die_on_exec_failure(args[i], errno);
}
#endif

static void wait_application_process(pid_t pid)
{
  XBT_DEBUG("Waiting for the model-checked process");
  int status;

  // The model-checked process SIGSTOP itself to signal it's ready:
  xbt_assert(waitpid(pid, &status, WAITPID_CHECKED_FLAGS) == pid && WIFSTOPPED(status) && WSTOPSIG(status) == SIGSTOP,
             "Could not wait model-checked process");

  errno = 0;
#ifdef __linux__
  ptrace(PTRACE_SETOPTIONS, pid, nullptr, PTRACE_O_TRACEEXIT);
  ptrace(PTRACE_CONT, pid, 0, 0);
#elif defined BSD
  ptrace(PT_CONTINUE, pid, (caddr_t)1, 0);
#else
  xbt_die("no ptrace equivalent coded for this platform, stateful model-checking is impossible.");
#endif
  xbt_assert(errno == 0,
             "Ptrace does not seem to be usable in your setup (errno: %d). "
             "If you run from within a docker, adding `--cap-add SYS_PTRACE` to the docker line may help. "
             "If it does not help, please report this bug.",
             errno);
  XBT_DEBUG("%d ptrace correctly setup.", getpid());
}

/* When this constructor is called, no other checkerside exists */
CheckerSide::CheckerSide(const std::vector<char*>& args)
{
  count_++;
  XBT_DEBUG("Create a CheckerSide.");

  // Create an AF_UNIX socketpair used for exchanging messages between the model-checker process (ancestor)
  // and the application process (child)
  int sockets[2];
  xbt_assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) != -1,
             "Could not create socketpair: %s.\nPlease increase the file limit with `ulimit -n 10000`.",
             strerror(errno));

#ifdef __linux__
  pid_ = spawn_application(sockets[0], sockets[1], args);
#else
  pid_ = fork();
  xbt_assert(pid_ >= 0, "Could not fork application process");

  if (pid_ == 0) {             // Child
    channel_.reset_socket(-1); // Close any previous parent-side socket
    ::close(sockets[1]);

    run_child_process(sockets[0], args);
  }
#endif

  // Parent (model-checker):
  ::close(sockets[0]);
  channel_.reset_socket(sockets[1]);
  channel_.on_peer_closed([this] { handle_waitpid(); });
  {
    const std::scoped_lock lock(app_pids_mutex_);
    app_pids_.insert(pid_);
  }

  try {
    XBT_DEBUG("Start the application");
    if (get_channel().send(MessageType::CONTINUE) != 0)
      throw xbt::errno_error();
    sync_with_app();
  } catch (const AssertionError& ae) {
    XBT_CRITICAL("Failed to get an answer from the child. The error was '%s'\n%s", ae.what(),
                 ae.resolve_backtrace().c_str());
    XBT_CRITICAL("Use valgrind to check whether your child process is segfaulting on start (instead of verifying your "
                 "code with simgrid-mc, verify valgrind that runs your code).");
    xbt_abort();
  }
}

CheckerSide::~CheckerSide()
{
  count_--;
  const std::scoped_lock lock(app_pids_mutex_);
  app_pids_.erase(pid_);
}

std::string CheckerSide::get_foreign_children() const
{
  // The paths are built in fixed buffers: in a std::string, a pid with one more digit could exceed the small string
  // optimization and allocate once more, and the allocations of a model checker verified by another one must not
  // depend on the pids
  std::vector<pid_t> children;
  std::array<char, 64> path;
  snprintf(path.data(), path.size(), "/proc/%d/task", static_cast<int>(pid_));
  if (DIR* tasks = opendir(path.data())) { // Without /proc (not on Linux), no child is seen
    while (const dirent* task = readdir(tasks)) {
      if (task->d_name[0] == '.')
        continue;
      snprintf(path.data(), path.size(), "/proc/%d/task/%s/children", static_cast<int>(pid_), task->d_name);
      std::ifstream file(path.data());
      for (pid_t child; file >> child;)
        children.push_back(child);
    }
    closedir(tasks);
  }

  std::string res;
  const std::scoped_lock lock(app_pids_mutex_);
  for (pid_t child : children) {
    if (app_pids_.contains(child))
      continue;
    // Skip the processes that are gone or zombies (such as dead applications that are not reaped yet). The state
    // follows the command name, which is in parentheses and may contain spaces and parentheses.
    snprintf(path.data(), path.size(), "/proc/%d/stat", static_cast<int>(child));
    std::ifstream stat_file(path.data());
    std::string stat;
    std::getline(stat_file, stat);
    auto name_start = stat.find('(');
    auto name_end   = stat.rfind(") ");
    if (name_start == std::string::npos || name_end == std::string::npos || stat[name_end + 2] == 'Z')
      continue;
    res += (res.empty() ? "" : ", ") + stat.substr(name_start, name_end - name_start + 1);
  }
  return res;
}

void CheckerSide::terminate()
{
  if (reaped_) // Its pid may belong to another process by now
    return;
  killed_by_us_ = true;
  kill(pid_, SIGKILL);
  handle_waitpid();
}

/* This constructor is called when cloning a checkerside to get its application to fork away */
CheckerSide::CheckerSide(int socket, CheckerSide* child_checker)
    : channel_(socket, child_checker->channel_), child_checker_(child_checker)
{
  count_++;

  const auto* answer = (s_mc_message_int_t*)(get_channel().expect_message(
      sizeof(s_mc_message_int_t), MessageType::FORK_REPLY, "Could not receive answer to FORK_REPLY"));

  xbt_assert(answer->value != 0, "Error while forking the application.");
  pid_ = static_cast<int>(answer->value);
  channel_.on_peer_closed([this] { handle_waitpid(); });
  {
    const std::scoped_lock lock(app_pids_mutex_);
    app_pids_.insert(pid_);
  }
}

[[noreturn]] static void handle_sigalarm(int)
{
  perror("Going to die of SIGALRM (the child process failed to connect within the 5 seconds time limit). Reason");
  xbt_die("The model-checker is bailing out now.");
}

std::unique_ptr<CheckerSide> CheckerSide::clone(int master_socket, const std::string& master_socket_name, bool snapshot)
{
  if (is_one_way)
    return nullptr;

  s_mc_message_fork_t m = {};
  m.type                = MessageType::FORK;
  xbt_assert(master_socket_name.size() == MC_SOCKET_NAME_LEN);
  std::copy_n(begin(master_socket_name), MC_SOCKET_NAME_LEN, begin(m.socket_name));
  m.snapshot = snapshot;
  xbt_assert(get_channel().send(m) == 0, "Could not ask the app to fork on need.");

  // The application answers first, with the pid of its clone, or a refusal when it has child processes of its own
  const auto* answer = (s_mc_message_int_t*)get_channel().expect_message(
      sizeof(s_mc_message_int_t), MessageType::FORK_REPLY, "Could not receive the answer to FORK");
  if (answer->value == MC_FORK_REFUSED)
    return nullptr;
  xbt_assert(answer->value != 0, "Error while forking the application.");

  /* Accept an incomming socket under a 5 seconds time limit*/
  struct sigaction action;
  memset(&action, 0, sizeof(action));
  action.sa_handler = handle_sigalarm;
  sigaction(SIGALRM, &action, nullptr); /* Override the default behaviour which would be to end the process */
  alarm(5);
  int sock = accept(master_socket, nullptr /* I know who's connecting*/, nullptr);
  int real_errno = errno;
  alarm(0);
  errno = real_errno;

  if (sock <= 0) {
    switch (errno) {
      case EMFILE:
        xbt_die("Cannot accept the incomming connection of the forked app: the per-process limit on the number of open "
                "file has been reached (errno: EMFILE).\n"
                "You may want to increase the limit using for example `ulimit -n 10000` to improve the overall "
                "performance.");
      case ENFILE:
        xbt_die("Cannot accept the incomming connection of the forked app: the system-wide limit on the number of open "
                "file has been reached (errno: ENFILE).\n"
                "If you want to push the limit, try increasing the value in /proc/sys/fs/file-max (at your own risk).");
      default:
        perror("Cannot accept the incomming connection of the forked app.");
        xbt_die("Bailing out now.");
    }
  }

  auto clone              = std::make_unique<CheckerSide>(sock, this);
  clone->replayed_traces_ = replayed_traces_;
  return clone;
}

void CheckerSide::peek_assertion_failure()
{
  /* Handle an ASSERTION message if any */
  auto [more_data, type] = get_channel().peek_message_type();
  if (not more_data) // The app closed the socket. It must be dead by now.
    handle_waitpid();
  if (type == MessageType::ASSERTION_FAILED)
    Exploration::get_instance()->report_assertion_failure(); // This is a noreturn function
}

Transition* CheckerSide::handle_simcall(Aid aid, int times_considered, bool new_transition)
{
  if (not is_one_way) {
    s_mc_message_simcall_execute_t execute = {};
    execute.type                           = MessageType::SIMCALL_EXECUTE;
    execute.aid_                           = aid.value();
    execute.times_considered_              = times_considered;
    execute.want_transition                = new_transition;
    get_channel().send(execute);
  } else {
    XBT_DEBUG("Not sending EXECUTE as we're one way");
  }

  peek_assertion_failure();

  const auto* answer = (s_mc_message_simcall_execute_answer_t*)(get_channel().expect_message(
      sizeof(s_mc_message_simcall_execute_answer_t), MessageType::SIMCALL_EXECUTE_REPLY,
      "Could not receive answer to SIMCALL_EXECUTE"));
  xbt_assert(answer->aid == aid.value(), "The application did not execute the expected actor (expected %d, ran %d)",
             aid.c_val(), answer->aid);

  if (new_transition) {
    auto* t = deserialize_transition(aid, times_considered, channel_);
    XBT_DEBUG("Got a transtion: %s", t->to_string(true).c_str());
    t->deserialize_memory_tracker(channel_);
    return t;
  }
  XBT_DEBUG("No need for transitions today");
  return nullptr;
}

std::vector<smemory::Location>
CheckerSide::handle_replay(const std::deque<std::pair<Aid, time_considered_t>>& to_replay,
                           const std::deque<std::pair<Aid, time_considered_t>>& to_replay_and_actor_status,
                           unsigned long start_depth, bool then_one_way, bool debug, uintptr_t location,
                           const State* one_way_start)
{
  long unsigned msg_length = to_replay.size() + to_replay_and_actor_status.size() + 1;

  auto replay_msg                  = s_mc_message_replay_t{};
  replay_msg.type                  = MessageType::REPLAY;
  replay_msg.debug                 = debug;
  replay_msg.watch                 = location;
  replay_msg.length                = msg_length;
  replay_msg.then_one_way          = then_one_way;
  xbt_assert(not then_one_way or _sg_mc_strategy != "pct" or one_way_start != nullptr,
             "The pct strategy needs the state where the application goes one way");
  replay_msg.one_way = get_one_way_message(then_one_way ? one_way_start : nullptr);

  auto aids = (Aid::storage_type*)alloca(sizeof(Aid::storage_type) * msg_length);
  auto times = (time_considered_t*)alloca(sizeof(time_considered_t) * msg_length);

  XBT_DEBUG("send a replay of size %lu", msg_length);
  int i = 0;
  for (auto const& [aid, time] : to_replay) {
    // Aid are valid by construction, no need for an assert here
    xbt_assert(
        (int)time < (int)(mc::static_config::max_time_considered - 1),
        "Overflow on the time_considered value. %d is larger than max_time_considered defined in smemory_config.hpp",
        time);
    aids[i]  = aid.value();
    times[i] = time;
    i++;
  }
  // Signal the end of the first part
  aids[i]  = static_cast<Aid::storage_type>(-1);
  times[i] = mc::static_config::max_time_considered - 1;
  i++;

  for (auto const& [aid, time] : to_replay_and_actor_status) {
    xbt_assert(
        (int)time < (int)mc::static_config::max_time_considered,
        "Overflow on the time_considered value. %d is larger than max_time_considered defined in smemory_config.hpp",
        time);
    aids[i]  = aid.value();
    times[i] = time;
    i++;
  }

  get_channel().pack(&replay_msg, sizeof(replay_msg));
  get_channel().pack(aids, sizeof(Aid::storage_type) * msg_length);
  get_channel().pack(times, sizeof(time_considered_t) * msg_length);

  xbt_assert(get_channel().send() == 0, "Could not send message to the app: %s", strerror(errno));

  replayed_traces_.resize(start_depth);
  for ([[maybe_unused]] const auto& [aid, time] : to_replay) {
    auto trace = std::make_shared<smemory::MemoryAccessTrace>();
    trace->deserialize(get_channel());
    replayed_traces_.push_back(std::move(trace));
  }
  std::vector<smemory::Location> atomics(to_replay.size());
  for (auto& location : atomics) { // One by one, as a long replay has more of them than the buffer can hold
    auto [more, data] = get_channel().receive(sizeof(smemory::Location));
    if (not more)
      get_channel().peer_closed("Could not receive the locations of the atomics of the replay");
    memcpy(&location, data, sizeof(smemory::Location));
  }

  if (then_one_way || not to_replay_and_actor_status.empty()) {
    is_one_way             = true;
    remaining_in_sequence_ = then_one_way ? 0 : to_replay_and_actor_status.size();
  } else // Wait for the application to signal that it is waiting
    sync_with_app();
  return atomics;
}

void CheckerSide::finalize(bool terminate_asap)
{
  if (finalized_)
    return;
  finalized_ = true;

  if (is_one_way) {
    this->killed_by_us_ = true;
    kill(pid_, SIGTERM);
    return;
  }
  s_mc_message_int_t m = {};
  m.type               = MessageType::FINALIZE;
  m.value              = terminate_asap;
  xbt_assert(get_channel().send(m) == 0, "Could not ask the app to finalize on need");

  get_channel().expect_message(sizeof(s_mc_message_t), MessageType::FINALIZE_REPLY,
                               "Could not receive answer to FINALIZE");
}

Aid CheckerSide::get_aid_of_next_transition()
{
  auto [more_data, type] = get_channel().peek_message_type();

  if (not more_data) { // The app closed the socket. It must be dead by now.
    handle_waitpid();
    return Aid::INVALID;
  }

  if (type == MessageType::WAITING) {
    get_channel().expect_message(sizeof(s_mc_message_t), MessageType::WAITING,
                                 "Could not receive MessageType::WAITING");
    is_one_way             = false;
    remaining_in_sequence_ = 0;
    return Aid::INVALID;
  } else {
    auto [more_data2, got] = get_channel().peek(sizeof(struct s_mc_message_simcall_execute_answer_t));
    xbt_assert(more_data2);
    const auto* msg = static_cast<struct s_mc_message_simcall_execute_answer_t*>(got);
    xbt_assert(msg->type == MessageType::SIMCALL_EXECUTE_REPLY,
               "The next message on the wire is not a SIMCALL_EXECUTE as expected but a %s",
               is_valid_MessageType((int)msg->type) ? to_c_str(msg->type) : "invalid message");

    return Aid(msg->aid);
  }
}

void CheckerSide::sync_with_app()
{
  peek_assertion_failure(); // Does not return in case of failure
  if (is_one_way)
    return;

  /* Stop waiting for eventual ASSERTION message when we get something else, that must be WAITING */
  get_channel().expect_message(sizeof(s_mc_message_t), MessageType::WAITING, "Could not receive MessageType::WAITING");
}

void CheckerSide::wait_for_requests()
{
  if (remaining_in_sequence_ > 0) // Report the failures of this transition before creating the next state
    peek_assertion_failure();
  else if (not is_one_way)
    sync_with_app();
}

bool CheckerSide::handle_dead_child(int status) const
{
#ifdef __linux__
  /* PTRACE_O_TRACEEXIT stops the child at the beginning of its exit, which lets us read its exit status. It then
   * remains stopped until we resume it, so resume it to let it finish dying: the next waitpid() reports its actual
   * death. */
  if (status >> 8 == (SIGTRAP | (PTRACE_EVENT_EXIT << 8))) {
    unsigned long eventmsg;
    xbt_assert(ptrace(PTRACE_GETEVENTMSG, pid_, 0, &eventmsg) != -1, "Could not get exit status");

    if (auto exit_status = static_cast<int>(eventmsg); WIFSIGNALED(exit_status) && not killed_by_us_)
      Exploration::get_instance()->report_crash(exit_status);
    xbt_assert(ptrace(PTRACE_CONT, pid_, 0, 0) != -1, "Could not PTRACE_CONT: %s", strerror(errno));
    return true;
  }
#endif

  // We don't care about non-lethal signals, just reinject them:
  if (WIFSTOPPED(status)) {
    XBT_DEBUG("Stopped with signal %i", (int)WSTOPSIG(status));
    errno = 0;
#ifdef __linux__
    ptrace(PTRACE_CONT, pid_, 0, WSTOPSIG(status));
#elif defined BSD
    ptrace(PT_CONTINUE, pid_, (caddr_t)1, WSTOPSIG(status));
#endif
    xbt_assert(errno == 0, "Could not PTRACE_CONT: %s", strerror(errno));
    return true;
  }

  if (WIFSIGNALED(status) && not killed_by_us_) // We did not send the kill signal ourselves, so report it
    Exploration::get_instance()->report_crash(status);
  XBT_DEBUG("Child process is over");
  return false;
}

void CheckerSide::handle_waitpid()
{
  if (reaped_)
    return;
  reaped_ = true;
  XBT_DEBUG("%d waits for the end of %d. %s", getpid(), pid_,
            child_checker_ == nullptr ? "Wait directly." : "Ask our proxy to wait for its child.");

  int status;
  if (child_checker_ == nullptr) { // Wait directly
    /* The root application is ptraced, so waitpid() also reports its ptrace stops (signal delivery, exit event) before
     * its actual death. Each of them must be handled before waiting again. */
    do {
      xbt_assert(waitpid(pid_, &status, WAITPID_CHECKED_FLAGS) == pid_, "Could not wait for pid %d: %s", pid_,
                 strerror(errno));
    } while (handle_dead_child(status));

  } else { // Ask our proxy to wait for us. The proxied application is not ptraced, so the proxy only reports its death
    s_mc_message_int_t request = {};
    request.type               = MessageType::WAIT_CHILD;
    request.value              = pid_;
    xbt_assert(child_checker_->get_channel().send(request) == 0,
               "Could not ask my child to waitpid its child for me: %s", strerror(errno));

    const auto* answer = (s_mc_message_int_t*)child_checker_->get_channel().expect_message(
        sizeof(s_mc_message_int_t), MessageType::WAIT_CHILD_REPLY, "Could not receive MessageType::WAIT_CHILD_REPLY");
    status = static_cast<int>(answer->value);
    if (WIFSIGNALED(status) && not killed_by_us_) // We did not send the kill signal ourselves, so report it
      Exploration::get_instance()->report_crash(status);
    XBT_DEBUG("Child process is over");
  }
}

s_mc_message_one_way_t CheckerSide::get_one_way_message(const State* start)
{
  s_mc_message_one_way_t msg{};
  msg.type             = MessageType::GO_ONE_WAY;
  msg.want_transitions = Exploration::need_actor_status_transitions();
  msg.is_pct           = (_sg_mc_strategy == "pct");
  msg.is_random        = (_sg_mc_strategy != "none" and not msg.is_pct);
  msg.random_seed      = _sg_mc_random_seed;
  if (msg.is_pct && start != nullptr)
    msg.pct = pct::one_way_start(*start);
  return msg;
}

void CheckerSide::go_one_way(const State* start)
{
  if (!is_one_way) {
    xbt_assert(_sg_mc_strategy != "pct" or start != nullptr,
               "The pct strategy needs the state where the application goes one way");
    is_one_way = true;
    auto msg   = get_one_way_message(start);
    xbt_assert(get_channel().send(msg) == 0, "Could not ask the application to go one way: %s", strerror(errno));
  }
}

void CheckerSide::execute_sequence(const KnownSequence& sequence)
{
  xbt_assert(not is_one_way && not sequence.steps.empty());
  // Nothing is replayed: replayed_traces_ is unchanged
  handle_replay({}, sequence.steps, replayed_traces_.size(), sequence.then_one_way, false, 0);
}

bool CheckerSide::restart(bool terminate_asap)
{
  s_mc_message_int_t m = {.type = MessageType::RESTART, .value = terminate_asap};
  xbt_assert(get_channel().send(m) == 0, "Could not ask the application to restart: %s", strerror(errno));
  const auto* answer = (s_mc_message_int_t*)get_channel().expect_message(
      sizeof(s_mc_message_int_t), MessageType::RESTART_REPLY, "Could not receive the answer to RESTART");
  if (answer->value == 0) { // The application refused, and finalizes as in finalize()
    finalized_ = true;
    get_channel().expect_message(sizeof(s_mc_message_t), MessageType::FINALIZE_REPLY,
                                 "Could not receive answer to FINALIZE");
    return false;
  }
  // The application is back to the state where it was forked
  replayed_traces_ = child_checker_->replayed_traces_;
  return true;
}

void CheckerSide::terminate_one_way()
{
  xbt_assert(is_one_way);

  auto [more_data, type] = get_channel().peek_message_type();
  while (more_data && type != MessageType::WAITING) {
    get_channel().expect_message(sizeof(type), type, "Could not receive the Message");
    auto [first, second] = get_channel().peek_message_type();
    more_data            = first;
    type                 = second;
  }

  get_channel().expect_message(sizeof(s_mc_message_t), MessageType::WAITING, "Could not receive MessageType::WAITING");
  is_one_way             = false;
  remaining_in_sequence_ = 0;
}

} // namespace simgrid::mc
