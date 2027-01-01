/* Copyright (c) 2016-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_REMOTE_APP_HPP
#define SIMGRID_MC_REMOTE_APP_HPP

#include "simgrid/forward.h"
#include "src/mc/api/ActorState.hpp"
#include "src/mc/remote/CheckerSide.hpp"
#include <cstdint>
#include <optional>

namespace simgrid::mc {

/** High-level view of the verified application, from the model-checker POV
 *
 *  This is expected to become the interface used by model-checking algorithms to control the execution of
 *  the application process during the exploration of the execution graph.
 *
 *  One day, this will allow parallel exploration, ie, the handling of several application processes (each encapsulated
 * in a separate CheckerSide objects) that explore several parts of the exploration graph.
 */
class XBT_PUBLIC RemoteApp {
private:
  std::unique_ptr<CheckerSide> checker_side_;
  std::unique_ptr<CheckerSide> application_factory_; // create checker_side_ by cloning this one
  // Whether finalize_app() restarted the current clone in place, for the next restore from the root
  bool restarted_ = false;
  // The restarts asked so far and the ones refused: model-check/restart-clones is given up when most are refused
  unsigned restarts_asked_   = 0;
  unsigned restarts_refused_ = 0;
  bool restart_wanted() const;
  bool can_restart() const;
  bool restart_in_place(bool terminate_asap);
  int master_socket_ = -1;
  std::string master_socket_name;

  const std::vector<char*> app_args_;

  // No copy:
  RemoteApp(RemoteApp const&) = delete;
  RemoteApp& operator=(RemoteApp const&) = delete;

public:
  /** Create a new session by executing the provided code in a fork()
   *
   *  This sets up the environment for the model-checked process
   *  (environment variables, sockets, etc.).
   *
   *  The code is expected to `exec` the model-checked application.
   *
   *  An additionnal name can be provided if different remote app are going to be created.
   */
  explicit RemoteApp(const std::vector<char*>& args, const std::string& additionnal_name = "");

  /** Rollback the application to the state passed as argument or to the beginning of history if from == nullptr */
  void restore_checker_side(CheckerSide* from, bool finalize_app = true);
  /** Make a clone of the checker side. The application is forked. */
  std::unique_ptr<CheckerSide> clone_checker_side();
  void wait_for_requests();

  /** Report the deadlock that the application reached: ask it to display its actors, then display the current trace */
  void display_deadlock() const;

  /** Ask the application to terminate, after its post-mortem analysis unless terminate_asap */
  void finalize_app(bool terminate_asap = false);

  /** Retrieve the max PID of the running actors */
  unsigned long get_maxpid() const;

  /* Get the list of actors that are ready to run at that step. Usually shorter than maxpid */
  void get_actors_status(std::vector<std::optional<simgrid::mc::ActorState>>& whereto) const;

  /** Take a transition. A new Transition is created iff the last parameter is true */
  Transition* handle_simcall(Aid aid, int times_considered, bool new_transition) const;

  /** Replay a whole sequence on the application with a single communication.
   *  The sequence is split in two: a first part that will only be replayed, and a second part that will
   *  be replayed and asked for actor status.
   *
   *  At each step, the first component is the aid to replay and the second component is the time_considered.
   *  start_depth is the depth of the state from which the application replays the sequence.
   *
   *  If then_one_way is true, the application picks the next transitions by itself after the sequence.
   *  If debug is true, the application is requested to display all debug info during the replay.
   *  If location is provided, this is watched during the replay.
   *
   *  @note: this call should be followed by |to_replay_and_actor_status| calls to get_actors_status. */
  std::vector<smemory::Location>
  replay_sequence(const std::deque<std::pair<Aid, time_considered_t>>& to_replay,
                  const std::deque<std::pair<Aid, time_considered_t>>& to_replay_and_actor_status,
                  unsigned long start_depth, bool then_one_way = false, bool debug = false, uintptr_t location = 0,
                  const State* one_way_start = nullptr);

  /** The memory accesses of the transitions replayed by the current application process (see CheckerSide) */
  const std::vector<std::shared_ptr<const smemory::MemoryAccessTrace>>& get_replayed_traces() const
  {
    return checker_side_->get_replayed_traces();
  }

  /** Read the aid in the SIMCALL_EXECUTE message that is expected to be next on the wire */
  Aid get_aid_of_next_transition() const { return checker_side_->get_aid_of_next_transition(); }

  /** Tell the checker side that the application should now pick transitions, execute them, send the reply and actor
   *  status until reaching a leaf or a problem */
  void go_one_way(const State* start) { checker_side_->go_one_way(start); }
  /** Ask the application to execute that sequence, whose answers are then read as in one way (see CheckerSide) */
  void execute_sequence(const KnownSequence& sequence) { checker_side_->execute_sequence(sequence); }
  bool is_one_way() const { return checker_side_->get_one_way(); }
  void terminate_one_way() { checker_side_->terminate_one_way(); }
};
} // namespace simgrid::mc

#endif
