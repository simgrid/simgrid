/* Copyright (c) 2016-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/explo/Exploration.hpp"
#include "simgrid/forward.h"
#include "simgrid/s4u/Engine.hpp"
#include "src/mc/api/Strategy.hpp"
#include "src/mc/api/states/SleepSetState.hpp"
#include "src/mc/api/states/State.hpp"
#include "src/mc/explo/CriticalTransitionExplorer.hpp"
#include "src/mc/explo/ReductedExplorer.hpp"
#include "src/mc/explo/odpor/Execution.hpp"
#include "src/mc/explo/odpor/RaceDetector.hpp"
#include "src/mc/mc_base.hpp"
#include "src/mc/mc_config.hpp"
#include "src/mc/mc_environ.h"
#include "src/mc/mc_exit.hpp"
#include "src/mc/smemory/MemoryAccessTrace.hpp"
#include "src/mc/transition/Transition.hpp"
#include "src/mc/transition/TransitionSynchro.hpp"
#include "xbt/log.h"
#include "xbt/random.hpp"
#include "xbt/string.hpp"

#include <algorithm>
#include <cstdint>
#include <format>
#include <memory>
#include <signal.h>
#include <string_view>
#include <sys/wait.h>
#include <utility>
#include <vector>

extern char** environ;

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_explo, mc, "Generic exploration algorithm of the model-checker");

namespace simgrid::mc {

static simgrid::config::Flag<std::string> cfg_dot_output_file{
    "model-check/dot-output", "Name of dot output file corresponding to graph state", ""};

Exploration* Exploration::instance_                         = nullptr; // singleton instance
std::vector<std::string> Exploration::command_line_;
std::unique_ptr<ExplorationStrategy> Exploration::strategy_ = std::make_unique<ExplorationStrategy>();

xbt::signal<void(State&, RemoteApp&)> Exploration::on_restore_state_signal;
xbt::signal<void(Transition*, RemoteApp&)> Exploration::on_transition_replay_signal;
xbt::signal<void(RemoteApp&)> Exploration::on_backtracking_signal;

xbt::signal<void(RemoteApp&)> Exploration::on_exploration_start_signal;
xbt::signal<void(State*, RemoteApp&)> Exploration::on_state_creation_signal;
xbt::signal<void(Transition*, RemoteApp&)> Exploration::on_transition_execute_signal;
xbt::signal<void(RemoteApp&)> Exploration::on_log_state_signal;

Exploration::Exploration(std::unique_ptr<RemoteApp> remote_app) : remote_app_(std::move(remote_app))
{
  // This awfull code should only be called when trying to create a critical transition explorer in the middle of
  // something else. It would be nice if someone smarter than me figured out a better way to do it.
  xbt_assert(instance_ != nullptr, "You shouldn't call this to create your first exploration");
  instance_               = this;
  is_looking_for_critical = true;
}

Exploration::Exploration()
{
  xbt_assert(instance_ == nullptr, "Cannot have more than one exploration instance");
  instance_ = this;

  starting_time_ = std::chrono::system_clock::now();

  simgrid::xbt::random::set_mersenne_seed(_sg_mc_random_seed);

  if (not cfg_dot_output_file.get().empty()) {
    dot_output_ = fopen(cfg_dot_output_file.get().c_str(), "w");
    xbt_assert(dot_output_ != nullptr, "Error open dot output file: %s", strerror(errno));

    fprintf(dot_output_, "digraph graphname{\n fixedsize=true; rankdir=TB; ranksep=.25; edge [fontsize=12]; node "
                         "[fontsize=10, shape=circle,width=.5 ]; graph [fontsize=10];\n");
  }
}

Exploration::~Exploration()
{
  if (dot_output_ != nullptr)
    fclose(dot_output_);
  instance_ = nullptr;
}

void Exploration::dot_output(const char* fmt, ...)
{
  if (dot_output_ != nullptr) {
    va_list ap;
    va_start(ap, fmt);
    vfprintf(dot_output_, fmt, ap);
    va_end(ap);
    fflush(dot_output_);
  }
}

void Exploration::log_state()
{
  if (not cfg_dot_output_file.get().empty()) {
    dot_output("}\n");
    fclose(dot_output_);
  }
  if (getenv(MC_ENV_SYSTEM_STATISTICS)) {
    int ret = system("free");
    if (ret != 0)
      XBT_WARN("Call to system(free) did not return 0, but %d", ret);
  }
  if (_sg_mc_debug_optimality)
    odpor::MazurkiewiczTraces::log_data();
}
// Make our tests fully reproducible despite the subtle differences of strsignal() across archs
static const char* signal_name(int status)
{
  switch (WTERMSIG(status)) {
    case SIGABRT: // FreeBSD uses "Abort trap" as a strsignal for SIGABRT
      return "Aborted";
    case SIGSEGV: // MacOSX uses "Segmentation fault: 11" for SIGKILL
      return "Segmentation fault";
    default:
      return strsignal(WTERMSIG(status));
  }
}

std::vector<std::string> Exploration::get_textual_trace(const RecordTrace& record, const McDataRace* race)
{
  std::vector<std::string> trace;
  for (auto const& transition : record) {
    auto const& call_location = transition->get_call_location();
    std::string line          = race == nullptr ? "" : xbt::string_printf("#%zu ", trace.size() + 1);
    if (not call_location.empty())
      line += xbt::string_printf("Actor %d in %s ==> simcall: %s", transition->aid_.c_val(), call_location.c_str(),
                                 transition->to_string().c_str());
    else
      line += xbt::string_printf("Actor %d in simcall %s", transition->aid_.c_val(), transition->to_string().c_str());
    trace.push_back(std::move(line));

    // The clock of each racing access is the rank of the transition that ends its segment, starting from 1
    if (race != nullptr) {
      int access = 1;
      for (auto const& [epoch, type] : {std::pair{race->first_mem_op_, race->first_mem_type_},
                                        std::pair{race->second_mem_op_, race->second_mem_type_}}) {
        if (epoch.get_clock() == Clock(trace.size())) {
          const char* op = "FREE";
          if (type == smemory::MemOpType::Read)
            op = "READ";
          else if (type == smemory::MemOpType::Write)
            op = "WRITE";
          trace.back().append(
              xbt::string_printf("     <== access %d (%s by actor %d) happened before this transition", access, op,
                                 epoch.get_aid().c_val()));
        }
        access++;
      }
    }
  }
  return trace;
}

void Exploration::run_critical_exploration_on_need(ExitStatus error)
{
  if (_sg_mc_max_errors == 0 && _sg_mc_search_critical_transition && not is_looking_for_critical) {
    auto re_this = dynamic_cast<ReductedExplorer*>(this);
    xbt_assert(re_this != nullptr,
               "Cannot start the critical exploration on a reduction-less exploration (ie, on UDPOR)");
    is_looking_for_critical = true;
    auto stack              = get_stack();
    CriticalTransitionExplorer explorer(std::move(remote_app_), std::move(re_this->reduction_), &stack);

    // This will be executed after the first (and only) critical exploration:
    // we raise the same error, so the checker can return the correct failure code in the end
    throw McError(error);
  }
}

XBT_ATTRIB_NORETURN void Exploration::report_crash(int status)
{
  if (WIFSIGNALED(status) && WTERMSIG(status) == SIGALRM) { // See start_transition_watchdog()
    XBT_INFO("*************************************************");
    XBT_INFO("** AN ACTOR DOES NOT REACH ITS NEXT TRANSITION **");
    XBT_INFO("*************************************************");
    XBT_INFO("%s", transition_timeout_message().c_str());
    XBT_INFO("Counter-example execution trace:");
    for (auto const& s : get_textual_trace())
      XBT_INFO("  %s", s.c_str());
    XBT_INFO("You can debug the problem (and see the whole details) by rerunning it through simgrid-mc with the same "
             "options, adding --cfg=model-check/replay:'%s'",
             get_record_trace().to_string().c_str());
    throw McError(ExitStatus::TRANSITION_TIMEOUT);
  }
  if (is_looking_for_critical)
    // already looking for critical
    throw McWarning(ExitStatus::PROGRAM_CRASH);
  else {
    XBT_INFO("**************************");
    XBT_INFO("** CRASH IN THE PROGRAM **");
    XBT_INFO("**************************");
    if (WIFSIGNALED(status))
      XBT_INFO("From signal: %s", signal_name(status));
    else if (WIFEXITED(status))
      XBT_INFO("From exit: %i", WEXITSTATUS(status));
    if (not xbt_log_no_loc)
      XBT_INFO("%s core dump was generated by the system.", WCOREDUMP(status) ? "A" : "No");

    XBT_INFO("Counter-example execution trace:");
    for (auto const& s : get_textual_trace())
      XBT_INFO("  %s", s.c_str());
    XBT_INFO("You can debug the problem (and see the whole details) by rerunning it through simgrid-mc with the same "
             "options, adding --cfg=model-check/replay:'%s'",
             get_record_trace().to_string().c_str());
    log_state();
  }

  errors_++;

  // This is used to let the opportunity to the exploration to do things about the app crashing
  // and only then launch the critical exploration by itself
  if (_sg_mc_max_errors == 0 && _sg_mc_search_critical_transition)
    throw McWarning(ExitStatus::PROGRAM_CRASH);

  if (_sg_mc_max_errors >= 0 && errors_ > _sg_mc_max_errors)
    throw McError(ExitStatus::PROGRAM_CRASH);

  throw McWarning(ExitStatus::PROGRAM_CRASH);
}

XBT_ATTRIB_NORETURN void Exploration::report_assertion_failure()
{
  if (is_looking_for_critical)
    // already looking for critical
    throw McWarning(ExitStatus::SAFETY);
  else {
    XBT_INFO("**************************");
    XBT_INFO("*** PROPERTY NOT VALID ***");
    XBT_INFO("**************************");
    XBT_INFO("Counter-example execution trace:");
    for (auto const& s : get_textual_trace())
      XBT_INFO("  %s", s.c_str());
    XBT_INFO("You can debug the problem (and see the whole details) by rerunning it through simgrid-mc with the same "
             "options, adding --cfg=model-check/replay:'%s'",
             get_record_trace().to_string().c_str());
    log_state();
  }

  // FIXME: this shouldn't be called errors, but smthing like "errors_nb_"
  errors_++;

  // This is used to let the opportunity to the exploration to do things about the app crashing
  // and only then launch the critical exploration by itself
  if (_sg_mc_max_errors == 0 && _sg_mc_search_critical_transition)
    throw McWarning(ExitStatus::SAFETY);

  if (_sg_mc_max_errors >= 0 && errors_ > _sg_mc_max_errors)
    throw McError(ExitStatus::SAFETY);

  throw McWarning(ExitStatus::SAFETY);
}
void Exploration::debug_replay(uintptr_t location)
{
  std::deque<std::pair<Aid, time_considered_t>> recipe;
  std::deque<std::pair<Aid, time_considered_t>> recipe_needing_actor_status;
  auto* state       = get_stack().back().get();
  State* root_state = nullptr;
  for (; state != nullptr; state = state->get_parent_state()) {
    if (state->get_transition_in() != nullptr) { // The root has no transition_in
      xbt_assert(state->has_been_initialized());

      auto const& internal = state->get_internal_transitions();
      for (auto it = internal.rbegin(); it != internal.rend(); ++it)
        recipe.push_front({(*it)->aid_, (*it)->times_considered_});
      recipe.push_front({state->get_transition_in()->aid_, state->get_transition_in()->times_considered_});
    } else
      root_state = state;
  }
  for (unsigned i = 0; i < recipe.size(); i++) {
    xbt_assert(
        recipe[i].first.has_value(),
        "Transition of depth %u is about no defined actor, or your application makes over config::max_threads threads",
        i);
    xbt_assert(recipe[i].second >= 0, "Transition of depth %u is played %d times", i, recipe[i].second);
    xbt_assert((int)recipe[i].second <= (int)mc::static_config::max_time_considered,
               "Transition of depth %u is played %d times, which is larger than max_time_considered defined in "
               "smemory_config.hpp",
               i, recipe[i].second);
  }

  /* restart from the root */
  get_remote_app().restore_checker_side(nullptr, true);
  on_restore_state_signal(*root_state, get_remote_app());

  XBT_DEBUG("Sending sequence for a replay (without actor_status): %s",
            std::accumulate(recipe.begin(), recipe.end(), std::string(), [](std::string a, auto b) {
              return std::format("{};<{}/{}>", a, b.first.c_val(), b.second);
            }).c_str());

  get_remote_app().replay_sequence(recipe, recipe_needing_actor_status, 0, false, true, location);
}
void Exploration::check_deadlock(const State& state)
{
  if (state.is_deadlock()) {

    // If we are looking for the critical transition, finding errors is normal
    // keep going, we want a correct trace!
    if (is_looking_for_critical)
      return;

    get_remote_app().display_deadlock();

    if (_sg_mc_autoreplay)
      debug_replay();

    errors_++;
    run_critical_exploration_on_need(ExitStatus::DEADLOCK);

    if (_sg_mc_max_errors >= 0 && errors_ > _sg_mc_max_errors) {
      throw McError(ExitStatus::DEADLOCK);
    }
  }

  if (soft_timouted()) {
    XBT_INFO("Soft timeout after %d seconds. Gracefully exiting.", _sg_mc_soft_timeout.get());
    get_remote_app().finalize_app(true);
    exit(0);
  }
}

void Exploration::report_correct_execution(State* last_state) const
{
  XBT_DEBUG("A correct execution has been reported !");
  last_state->register_as_correct();
  if (is_looking_for_critical)
    throw McError(ExitStatus::SUCCESS);
}

void Exploration::log_data_race(const McDataRace& e, const RecordTrace& trace)
{
  for (auto const& line : odpor::describe_data_race(e, "transition"))
    XBT_INFO("%s", line.c_str());
  XBT_INFO("Execution leading to the race:");
  for (auto const& frame : get_textual_trace(trace, &e))
    XBT_INFO("  %s", frame.c_str());
  if (xbt_log_no_loc) {
    XBT_INFO("To see the source line of each access, rerun this execution through simgrid-mc with the same options, "
             "adding --cfg=model-check/replay:'%s' (the --cfg=model-check/watch option is also useful to get more "
             "information, but I cannot tell the exact option to pass because --log=no_loc is used)",
             trace.to_string().c_str());
    return;
  }

  // The command replaying this execution: the variables of sthread, then the command line of simgrid-mc with the replay
  // option first (some options are only accepted once the replay is set), instead of the replay and watch options that
  // it may already have. The replay watches the racing address itself, as its memory layout differs from this one.
  const std::string replay = "--cfg=model-check/replay:";
  const std::string watch  = "--cfg=model-check/watch:";
  auto quote               = [](std::string_view word) {
    if (not word.empty() &&
        word.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-+=%@:,./") ==
            std::string_view::npos)
      return std::string(word);
    std::string res = "'";
    for (char c : word)
      res += c == '\'' ? "'\\''" : std::string(1, c);
    return res + "'";
  };
  std::string command;
  for (char** env = environ; *env != nullptr; env++)
    if (std::string_view var(*env); var.starts_with("STHREAD_")) {
      size_t equal = var.find('=');
      command += std::string(var.substr(0, equal + 1)) + quote(var.substr(equal + 1)) + " ";
    }
  command += quote(command_line_.empty() ? "simgrid-mc" : command_line_[0]) + " " + quote(replay + trace.to_string());
  for (size_t i = 1; i < command_line_.size(); i++)
    if (not command_line_[i].starts_with(replay) && not command_line_[i].starts_with(watch))
      command += " " + quote(command_line_[i]);
  XBT_INFO("To see the source line of each access, replay this execution with:");
  XBT_INFO("  %s", command.c_str());
}

void Exploration::report_data_race(const McDataRace& e)
{
  log_data_race(e, get_record_trace());
  log_state();

  if (_sg_mc_autoreplay)
    debug_replay(e.location_);
  else
    get_remote_app().finalize_app(true);
}

bool Exploration::empty()
{
  std::vector<std::optional<simgrid::mc::ActorState>> actors;
  get_remote_app().get_actors_status(actors);
  return std::ranges::none_of(actors,
                      [](const std::optional<simgrid::mc::ActorState>& kv) { return kv.has_value(); });
}

bool Exploration::soft_timouted() const
{
  if (_sg_mc_soft_timeout < 0)
    return false;

  return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now() - starting_time_).count() >
         _sg_mc_soft_timeout;
}

KnownSequence Exploration::get_known_sequence(State& state, Aid next)
{
  KnownSequence res;
  if (not can_go_one_way() || _sg_mc_strategy != "none") // The random choices are unpredictable
    return res;

  time_considered_t times = state.get_actor_at(next).get_times_considered();
  res.steps.emplace_back(next, times);
  if (get_model_checking_reduction() != ReductionMode::odpor)
    return res;

  // ODPOR inserts whole wakeup sequences in the tree, as chains of states that are not initialized yet: the first
  // opened transition of each of them is the next one to be explored. The exploration then goes on from the last state.
  StatePtr child = state.get_children_state_of_aid(next, times);
  bool stop = false;
  while (child != nullptr && not child->has_been_initialized() && not stop) {
    // The application must be idle in the states to checkpoint, to be forked
    if (_sg_mc_cached_states_interval > 0 && child->get_num() % _sg_mc_cached_states_interval == 0) {
      stop = true;
    } else {
      const auto opened = child->get_opened_transitions();
      if (opened.empty()) {
        res.then_one_way = static_cast<const SleepSetState*>(child.get())->can_go_one_way();
        stop = true;
      } else {
        next = opened.front()->aid_;
        res.steps.emplace_back(next, 0); // The variants of a transition are explored in order
        child = child->get_children_state_of_aid(next, 0);
      }
    }
  }
  return res;
}

void Exploration::backtrack_remote_app_to_state(RemoteApp& remote_app, State* target_state, bool finalize_app,
                                                const KnownSequence& next_steps)
{
  on_backtracking_signal(remote_app);
  XBT_DEBUG("Backtracking to state #%lu", target_state->get_num());

  std::deque<Transition*> replayed_transitions;
  std::deque<std::pair<Aid, time_considered_t>> recipe;
  std::deque<std::pair<Aid, time_considered_t>> recipe_needing_actor_status;
  std::deque<StatePtr> state_needing_actor_status;
  auto* state       = target_state;
  State* root_state = nullptr;
  for (; state != nullptr && not state->has_state_factory(); state = state->get_parent_state()) {
    if (state->get_transition_in() != nullptr) { // The root has no transition_in
      if (not state->has_been_initialized()) {
        recipe_needing_actor_status.push_front(
            {state->get_transition_in()->aid_, state->get_transition_in()->times_considered_});
        state_needing_actor_status.push_front(state);
      } else {
        // The internal transitions of a macro-state, then its incoming one
        auto const& internal = state->get_internal_transitions();
        for (auto it = internal.rbegin(); it != internal.rend(); ++it) {
          replayed_transitions.push_front(it->get());
          recipe.push_front({(*it)->aid_, (*it)->times_considered_});
        }
        replayed_transitions.push_front(state->get_transition_in().get());
        recipe.push_front({state->get_transition_in()->aid_, state->get_transition_in()->times_considered_});
      }
    } else
      root_state = state;
  }

  if (state == nullptr) { /* restart from the root */
    remote_app.restore_checker_side(nullptr, finalize_app);
    on_restore_state_signal(*root_state, remote_app);
  } else { /* Found an intermediate restart point */
    remote_app.restore_checker_side(state->get_state_factory(), finalize_app);
    on_restore_state_signal(*state, remote_app);
  }

  XBT_DEBUG("Sending sequence for a replay (without actor_status): %s",
            std::accumulate(recipe.begin(), recipe.end(), std::string(), [](std::string a, auto b) {
              return std::format("{};<{}/{}>", a, b.first.c_val(), b.second);
            }).c_str());
  XBT_DEBUG(
      "... (with actor_status): %s",
      std::accumulate(recipe_needing_actor_status.begin(), recipe_needing_actor_status.end(), std::string(),
                      [](std::string a, auto b) { return std::format("{};<{}/{}>", a, b.first.c_val(), b.second); })
          .c_str());

  bool then_one_way = next_steps.then_one_way;
  if (not state_needing_actor_status.empty()) {
    xbt_assert(next_steps.steps.empty(), "The next steps cannot be known before initializing the target state");
    then_one_way =
        target_state->get_opened_transitions().empty() && static_cast<SleepSetState*>(target_state)->can_go_one_way();
  }
  const auto& steps_with_status = next_steps.steps.empty() ? recipe_needing_actor_status : next_steps.steps;
  auto atomics = remote_app.replay_sequence(recipe, steps_with_status, state == nullptr ? 0 : state->get_depth(),
                                            then_one_way, false, 0, next_steps.steps.empty() ? target_state : nullptr);
  // The dependencies between atomics compare their locations, which may come from different processes: the
  // transitions of the prefix keep the ones of the process that first executed them
  for (unsigned i = 0; i < atomics.size(); i++) {
    const auto* transition = replayed_transitions[i];
    if (transition->type_ != Transition::Type::ATOMIC ||
        static_cast<const AtomicTransition*>(transition)->get_location() == atomics[i])
      continue;
    XBT_ERROR("The replay of '%s' by actor %d accessed %s instead of %s when it was first explored. The application "
              "does not allocate the same blocks in all its processes, so the dependencies between its atomic "
              "operations cannot be computed.",
              transition->to_string().c_str(), transition->aid_.c_val(), atomics[i].to_string().c_str(),
              static_cast<const AtomicTransition*>(transition)->get_location().to_string().c_str());
    throw McError(ExitStatus::NON_DETERMINISM);
  }

  XBT_DEBUG("Need to initialize %zu states (%zu in the replay actor_status side)", state_needing_actor_status.size(),
            recipe_needing_actor_status.size());

  // The Application is sending informations to update:
  //  - the incoming transition for all the state not yet visited
  //  - the actor status of the same states
  for (const auto& s : state_needing_actor_status) {
    s->update_incoming_transition_with_remote_app(remote_app, s->get_transition_in()->aid_,
                                                  s->get_transition_in()->times_considered_);
    s->initialize(remote_app);
  }

  // not thread-safe counts
  visited_states_count_ += recipe.size();
  backtrack_count_++;
  Transition::replayed_transitions_ += recipe.size();

  for (auto& transition : replayed_transitions)
    on_transition_replay_signal(transition, remote_app);

  // If we initialized something and it has not yet been given a possible thing to explore, pick something. The
  // application was already asked to go one way if possible.
  if (not state_needing_actor_status.empty() and not target_state->next_transition().has_value())
    static_cast<SleepSetState*>(target_state)->add_arbitrary_transition(remote_app);

  return;
}

}; // namespace simgrid::mc
