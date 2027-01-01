/* Copyright (c) 2007-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_REMOTE_EVENTLOOP_HPP
#define SIMGRID_MC_REMOTE_EVENTLOOP_HPP

#include "src/mc/api/Aid.hpp"
#include "src/mc/mc_forward.hpp"
#include "src/mc/remote/Channel.hpp"
#include "src/mc/remote/mc_protocol.h"
#include "src/mc/smemory/MemoryAccessTrace.hpp"
#include "src/mc/transition/Transition.hpp"

#include <deque>
#include <memory>
#include <mutex>
#include <unordered_set>

namespace simgrid::mc {

/** Transitions that the exploration is about to execute, so that they can be requested at once */
struct KnownSequence {
  std::deque<std::pair<Aid, time_considered_t>> steps;
  bool then_one_way = false; // Whether the application picks the next transitions after these ones
  KnownSequence() = default;
  KnownSequence(KnownSequence&&) noexcept = default;
  KnownSequence& operator=(KnownSequence&&) noexcept = default;
};

/* CheckerSide: All what the checker needs to interact with a given application process */

class CheckerSide {
  Channel channel_;
  pid_t pid_;
  static std::atomic_uint32_t count_;
  // The pids of the applications that have a CheckerSide, to tell them apart from the other children of an application
  static std::unordered_set<pid_t> app_pids_;
  static std::mutex app_pids_mutex_;
  // Because of the way we fork, the real app is our grandchild.
  // child_checker_ is a CheckerSide to our child that can waitpid our grandchild on our behalf
  CheckerSide* child_checker_ = nullptr;

  // In one way, the application is picking transitions, executing them, sending the transition and actor status until
  // reaching a leaf or a problem
  bool is_one_way = false;
  // Amount of transitions requested with the actor status that was not received yet, unless going one way after them
  size_t remaining_in_sequence_ = 0;
  // When max-depth is reached, we kill the child process but we don't want to report this as a failure
  bool killed_by_us_ = false;
  // Whether handle_waitpid() already reaped the application
  bool reaped_ = false;
  // Whether the application was already asked to terminate
  bool finalized_ = false;

  /* The memory accesses of the transitions that this process replayed, by position in the execution. They may differ
   * from the ones of their first execution, done by another process (e.g., with another memory layout). Null for the
   * transitions that this process executed first, whose Transition holds the accesses. Inherited by the clones. */
  std::vector<std::shared_ptr<const smemory::MemoryAccessTrace>> replayed_traces_;

  /* Handles one waitpid() status of our ptraced child: resumes it if stopped, reports its crash if any (noreturn).
   * Returns whether the child is still alive, i.e. whether more statuses are to come. */
  bool handle_dead_child(int status) const;
  /** The request to go one way from the given state (needed by the pct strategy) */
  static s_mc_message_one_way_t get_one_way_message(const State* start);

public:
  /* Called when the application closed its socket or was asked to terminate, so it is dying. SIGCHLD is left to its
   * default disposition and never handled, so this is the only place where our child gets reaped: there is exactly one
   * process to wait for and no death can be missed. Blocks until the child is dead, reporting its crash if any
   * (noreturn). Does nothing if the child was already reaped. */
  void handle_waitpid();
  explicit CheckerSide(int socket, CheckerSide* child_checker);
  explicit CheckerSide(const std::vector<char*>& args);
  ~CheckerSide();

  // No copy:
  /* Create a new CheckerSide by forking the currently existing one, and connect it through the master_socket. With
   * snapshot, the clone saves its memory when it starts, so that restart() can bring it back to that state. */
  std::unique_ptr<CheckerSide> clone(int master_socket, const std::string& master_socket_name, bool snapshot = false);
  /** Whether this application is a clone of that factory, idle in its message loop, that restart() can restore */
  bool can_restart_from(const CheckerSide* factory) const
  {
    return child_checker_ == factory && not is_one_way && remaining_in_sequence_ == 0 && not finalized_ && not reaped_;
  }
  /** Ask a clone saved by clone(..., true) to restore its memory, to explore a new trace from where it was forked.
   *  Returns false if the application refused: it then finalizes, as with finalize(terminate_asap). */
  bool restart(bool terminate_asap);

  CheckerSide(CheckerSide const&) = delete;
  CheckerSide& operator=(CheckerSide const&) = delete;
  CheckerSide& operator=(CheckerSide&&) = delete;

  // To avoid file descriptor exhaustion
  static unsigned get_count() { return count_; }
  /** The names of the live child processes of the application that are not applications of the checker, separated by
   *  commas, or an empty string if there are none. A fork() of the application would not copy these processes, so the
   *  copy would share them with the original. Reads /proc: not on hot paths. */
  std::string get_foreign_children() const;
  /** Kills the application and waits for its death, unless it was already reaped */
  void terminate();
  /* Communicating with the application */
  Channel const& get_channel() const { return channel_; }
  Channel& get_channel() { return channel_; }

  void sync_with_app();
  /** Wait until the application reaches its next transitions, after handle_simcall() */
  void wait_for_requests();

  /** Ask the application to run one step. A transition is built iff new_transition = true */
  Transition* handle_simcall(Aid aid, int times_considered, bool new_transition);

  /** Check whether there is an assertion failure on the wire, or whether the application died.
   *  Does not return if the application failed an assertion or crashed: the failure gets reported instead. */
  void peek_assertion_failure();

  /** Ask the application to run a full sequence of transition, starting from the state of depth start_depth. The
   *  memory accesses of to_replay are stored in replayed_traces_. The checker will receive
   *  |to_replay_and_actor_status| answers of type actor_status, to be read as in one way. If then_one_way, the
   *  application then picks the next transitions by itself, from the state one_way_start. If the last transition of the
   * sequence is disabled, the application skips it and stops there. Returns the location of the atomic operation of
   * each transition of to_replay in this process, or a default one for the transitions that are not atomics. */
  std::vector<smemory::Location>
  handle_replay(const std::deque<std::pair<Aid, time_considered_t>>& to_replay,
                const std::deque<std::pair<Aid, time_considered_t>>& to_replay_and_actor_status,
                unsigned long start_depth, bool then_one_way, bool debug, uintptr_t location,
                const State* one_way_start = nullptr);
  const std::vector<std::shared_ptr<const smemory::MemoryAccessTrace>>& get_replayed_traces() const
  {
    return replayed_traces_;
  }

  /** Read the aid in the SIMCALL_EXECUTE message that is expected to be next on the wire */
  Aid get_aid_of_next_transition();

  /** Ask the application to terminate, after its post-mortem analysis unless terminate_asap. Does nothing if this was
   *  already requested. */
  void finalize(bool terminate_asap = false);

  /* Interacting with the application process */
  pid_t get_pid() const { return pid_; }

  /** Lets the application pick the next transitions by itself, from the given state */
  void go_one_way(const State* start);

  /** Ask the application to execute this sequence from its current state, without waiting for the answers. They are
   * read as in one way by the next calls to handle_simcall() and RemoteApp::get_actors_status(), which must follow
   * exactly that sequence. Unless going one way after the sequence, the one way mode stops by itself once the last
   * actor status is received. */
  void execute_sequence(const KnownSequence& sequence);
  /** To be called after receiving each actor status */
  void on_actors_status_received()
  {
    if (remaining_in_sequence_ > 0) {
      --remaining_in_sequence_;
      if (remaining_in_sequence_ == 0)
        is_one_way = false;
    }
  }

  bool get_one_way() const { return is_one_way; }
  void terminate_one_way();
};

} // namespace simgrid::mc

#endif
