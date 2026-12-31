/* Copyright (c) 2016-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_CHECKER_HPP
#define SIMGRID_MC_CHECKER_HPP

#include <chrono>
#include "simgrid/forward.h"
#include "src/mc/api/RemoteApp.hpp"
#include "src/mc/api/Strategy.hpp"
#include "src/mc/explo/reduction/Reduction.hpp"
#include "src/mc/mc_config.hpp"
#include "src/mc/mc_exit.hpp"
#include "src/mc/mc_record.hpp"
#include "xbt/asserts.h"
#include "xbt/log.h"
#include <atomic>
#include <cstdint>
#include <xbt/Extendable.hpp>

#include <memory>

namespace simgrid::mc {

/** A model-checking exploration algorithm
 *
 *  This is an abstract base class used to group the data, state, configuration
 *  of a model-checking algorithm.
 *
 *  Implementing this interface will probably not be really mandatory,
 *  you might be able to write your model-checking algorithm as plain
 *  imperative code instead.
 *
 *  It is expected to interact with the model-checked application through the
 * `RemoteApp` interface (that is currently not perfectly sufficient to that extend). */
// abstract
class Exploration : public xbt::Extendable<Exploration> {
  std::unique_ptr<RemoteApp> remote_app_;
  static std::unique_ptr<ExplorationStrategy> strategy_;
  static Exploration* instance_;
  static std::vector<std::string> command_line_; // Of simgrid-mc, to tell how to replay an execution

  int errors_       = 0; // Amount of errors seen so far; tested against model-check/max-errors

  /** @brief Wether the current exploration is a CriticalTransitionExplorer */
  bool is_looking_for_critical = false;

protected:
  std::atomic_ulong backtrack_count_      = 0; // for statistics
  std::atomic_ulong visited_states_count_ = 0; // for statistics

  std::chrono::system_clock::time_point starting_time_; // For timeouts

  FILE* dot_output_ = nullptr;

  bool one_way_disabled_ = false;

public:
  explicit Exploration();
  void initialize_remote_app(const std::vector<char*>& args) { remote_app_ = std::make_unique<RemoteApp>(args); }
  explicit Exploration(std::unique_ptr<RemoteApp> remote_app);
  virtual ~Exploration();

  static Exploration* get_instance() { return instance_; }
  static void set_command_line(std::vector<std::string> command_line) { command_line_ = std::move(command_line); }
  static ExplorationStrategy* get_strategy() { return strategy_.get(); }
  // No copy:
  Exploration(Exploration const&)            = delete;
  Exploration& operator=(Exploration const&) = delete;

  /** Main function of this algorithm */
  virtual void run() = 0;

  /** Allows the exploration to report that it found a correct execution. This updates a bool informations
   *  in corresponding states, and eventually rise an exception if we were looking for the critical transition. */
  void report_correct_execution(State* last_state) const;

  /** Produce an error message corresponding to a data race in the application */
  void report_data_race(const McDataRace& e);

  /** Produce an error message indicating that the application crashed (status was produced by waitpid) */
  XBT_ATTRIB_NORETURN void report_crash(int status);
  /** Produce an error message indicating that a property was violated */
  XBT_ATTRIB_NORETURN void report_assertion_failure();
  /** Report the deadlock if this state is one. In that case, the application must currently be in that state. */
  void check_deadlock(const State& state);

  /** Returns the amount of deadlocks seen so far (if model-checker/max-deadlocks is not 0) */
  int errors_seen() const { return errors_; }

  /** Returns whether the soft timeout elapsed, asking to end the exploration at the next backtracking point */
  bool soft_timouted() const;

  /* sanity check returning true if there is no actor left in the simulation. Actors that are all blocked are a
   * deadlock, that the exploration must report. */
  bool empty();

  /** @brief Restore the application to that state, by rollback of a previously saved fork and replay the transitions
   * afterward
   *
   * @param finalize_app wether we should try to finalize the app before rollbacking. This should always be done,
   *                     except if you already know that the application is dead.
   * @param next_steps   what to execute right after the rollback, as with RemoteApp::execute_sequence(). Only possible
   *                     if the target state is initialized.
   */
  void backtrack_to_state(State* target_state, bool finalize_app = true, const KnownSequence& next_steps = {})
  {
    backtrack_remote_app_to_state(*remote_app_.get(), target_state, finalize_app, next_steps);
  }
  /** Re-run the current stack in a fresh application starting from the beginning, showing all available debug info */
  void debug_replay(uintptr_t location = 0);

  void backtrack_remote_app_to_state(RemoteApp& remote_app, State* target_state, bool finalize_app = true,
                                     const KnownSequence& next_steps = {});

  /** Returns the transitions that the exploration will execute from this initialized state, starting with the given
   *  actor. The result is empty if the application must be driven step by step. */
  static KnownSequence get_known_sequence(State& state, Aid next);

  /* These methods are callbacks called by the model-checking engine
   * to get and display information about the current state of the
   * model-checking algorithm: */

  /** Retrieve the current stack to build an execution trace */
  virtual RecordTrace get_record_trace() = 0;

  /** Generate a textual description of the given trace, annotated with the racing accesses if a race is given */
  static std::vector<std::string> get_textual_trace(const RecordTrace& trace, const McDataRace* race = nullptr);
  /** Generate a textual execution trace of the simulated application */
  std::vector<std::string> get_textual_trace(const McDataRace* race = nullptr)
  {
    return get_textual_trace(get_record_trace(), race);
  }
  /** Log a data race found at the end of the given trace */
  static void log_data_race(const McDataRace& e, const RecordTrace& trace);

  /** Log additional information about the state of the model-checker */
  virtual void log_state();

  virtual stack_t get_stack()
  {
    xbt_die("You asked for a combination of feature that is not yet supported by Mc Simgrid (most likely a combination "
            "of exploration algorithm + another special feature). If you really want to try this combination, reach "
            "out to us so we can cover those.");
  }

  RemoteApp& get_remote_app() { return *remote_app_.get(); }

  static xbt::signal<void(State&, RemoteApp&)> on_restore_state_signal;
  static xbt::signal<void(Transition*, RemoteApp&)> on_transition_replay_signal;
  static xbt::signal<void(RemoteApp&)> on_backtracking_signal;
  static xbt::signal<void(RemoteApp&)> on_exploration_start_signal;
  static xbt::signal<void(State*, RemoteApp&)> on_state_creation_signal;
  static xbt::signal<void(Transition*, RemoteApp&)> on_transition_execute_signal;
  static xbt::signal<void(RemoteApp&)> on_log_state_signal;

  /** Called once when the exploration starts */
  static void on_exploration_start(std::function<void(RemoteApp& remote_app)> const& f)
  {
    on_exploration_start_signal.connect(f);
  }
  /** Called each time that a new state is create */
  static void on_state_creation(std::function<void(State*, RemoteApp& remote_app)> const& f)
  {
    on_state_creation_signal.connect(f);
  }
  /** Called when executing a new transition */
  static void on_transition_execute(std::function<void(Transition*, RemoteApp& remote_app)> const& f)
  {
    on_transition_execute_signal.connect(f);
  }
  /** Called when displaying the statistics at the end of the exploration */
  static void on_log_state(std::function<void(RemoteApp&)> const& f) { on_log_state_signal.connect(f); }

  /** Called when the state to which we backtrack was not checkpointed state, forcing us to restore the initial state
   * before replaying some transitions */
  static void on_restore_state(std::function<void(State& state, RemoteApp& remote_app)> const& f)
  {
    on_restore_state_signal.connect(f);
  }
  /** Called when replaying a transition that was previously executed, to reach a backtracked state */
  static void on_transition_replay(std::function<void(Transition*, RemoteApp& remote_app)> const& f)
  {
    on_transition_replay_signal.connect(f);
  }
  /** Called each time that the exploration backtracks from a exploration end */
  static void on_backtracking(std::function<void(RemoteApp& remote_app)> const& f)
  {
    on_backtracking_signal.connect(f);
  }

  /** @brief Search for the critical transition on need
   *
   * Do nothing if we are already searching for that critical transition, or if the user disabled this beavior.
   * Otherwise, start a critical transition explorer and run it until its end.
   * A McError of value @param error is thrown after that exploration to get the correct output at the end of execution.
   */

  void run_critical_exploration_on_need(ExitStatus error);

  static bool need_actor_status_transitions()
  {
    return _sg_mc_debug or get_model_checking_reduction() == ReductionMode::udpor;
  }

  static bool can_go_one_way()
  {
    return _sg_mc_befs_threshold == 0 and _sg_mc_send_determinism == false and _sg_mc_comms_determinism == false and
           _sg_mc_one_way and not get_instance()->one_way_disabled_;
  }

  /** Print something to the dot output file*/
  void dot_output(const char* fmt, ...) XBT_ATTRIB_PRINTF(2, 3);
};

// External constructors so that the types (and the types of their content) remain hidden
XBT_PUBLIC Exploration* create_dfs_exploration(const std::vector<char*>& args, std::unique_ptr<Reduction> reduction);
XBT_PUBLIC Exploration* create_befs_exploration(const std::vector<char*>& args, std::unique_ptr<Reduction> reduction);
XBT_PUBLIC Exploration* create_parallelized_exploration(const std::vector<char*>& args,
                                                        std::unique_ptr<Reduction> reduction);

XBT_PUBLIC Exploration* create_communication_determinism_checker(const std::vector<char*>& args,
                                                                 std::unique_ptr<Reduction> reduction);
XBT_PUBLIC Exploration* create_udpor_checker(const std::vector<char*>& args);

} // namespace simgrid::mc

#endif
