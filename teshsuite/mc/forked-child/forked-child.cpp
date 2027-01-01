/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* An actor forks a child process in the middle of the execution, and waits for it at the end. A checkpoint taken after
 * the fork would not copy the child, so waitpid() would fail with ECHILD in the executions restored from it: the model
 * checker must stop taking checkpoints once the application has child processes.
 *
 * With FORK_EARLY, main() forks the child before the first transition. Each fork of the application would then share
 * it, so the model checker must restart the application for each explored trace instead, and reap each finished
 * execution: the checker must have no other child than the current execution.
 *
 * With CHILD_EXITS, the child exits right away, and the actor waits until it is a zombie before going on. A dead child
 * is not copied by a checkpoint either, so the checkpoints must also stop, and the application must not reap that child
 * itself when it forks (its own waitpid() would then fail). */

#include <simgrid/s4u.hpp>

#include "src/internal_config.h"
#include <cerrno>
#include <csignal>
#include <cstring>
#include <fstream>
#include <string>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace sg4 = simgrid::s4u;

static void lock_twice(sg4::MutexPtr mutex)
{
  for (int i = 0; i < 2; i++) {
    const std::scoped_lock lock(*mutex);
  }
}

static pid_t child;

static void fork_child()
{
  const pid_t parent = getpid();
  child              = fork();
  xbt_assert(child >= 0, "fork() failed: %s", strerror(errno));
  if (child == 0) {
#ifdef CHILD_EXITS
    _exit(0);
#endif
    prctl(PR_SET_PDEATHSIG, SIGKILL); // Do not survive a failure of the test
    if (getppid() != parent)          // The checker killed our parent before the prctl()
      _exit(0);
#ifndef SIMGRID_HAVE_MUSL
    closefrom(3);                     // Do not keep the socket to the model checker open
#endif
    pause();
    _exit(0);
  }
#ifdef CHILD_EXITS
  // Wait for the child to be a zombie: the state follows the command name, which is in parentheses
  const std::string stat_path = "/proc/" + std::to_string(child) + "/stat";
  for (bool zombie = false; not zombie;) {
    std::ifstream stat_file(stat_path);
    std::string stat;
    std::getline(stat_file, stat);
    auto name_end = stat.rfind(") ");
    zombie        = name_end != std::string::npos && stat[name_end + 2] == 'Z';
  }
#endif
}

#ifdef FORK_EARLY
static void check_no_sibling()
{
  std::string siblings;
  std::ifstream file("/proc/" + std::to_string(getppid()) + "/task/" + std::to_string(getppid()) + "/children");
  for (pid_t pid; file >> pid;)
    if (pid != getpid())
      siblings += " " + std::to_string(pid);
  xbt_assert(siblings.empty(), "The model checker did not reap its previous executions:%s", siblings.c_str());
}
#endif

static void forker()
{
  auto mutex = sg4::Mutex::create();
#ifdef FORK_EARLY
  check_no_sibling();
#else
  // Fork after a first transition, so that the root of the exploration has no child process
  lock_twice(sg4::Mutex::create());
  fork_child();
#endif

  // Create the other actor after the fork, so that all the explored interleavings start after it
  sg4::this_actor::get_host()->add_actor("worker", lock_twice, mutex);
  lock_twice(mutex);
#ifndef CHILD_EXITS
  kill(child, SIGTERM);
#endif
  int status;
  xbt_assert(waitpid(child, &status, 0) == child, "waitpid() failed: %s", strerror(errno));
}

int main(int argc, char* argv[])
{
  sg4::Engine e(&argc, argv);
  e.load_platform(argv[1]);
#ifdef FORK_EARLY
  fork_child();
#endif
  e.host_by_name("Tremblay")->add_actor("forker", forker);
  e.run();
  return 0;
}
