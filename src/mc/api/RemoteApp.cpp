/* Copyright (c) 2015-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/mc/api/RemoteApp.hpp"
#include "simgrid/forward.h"
#include "src/mc/api/ActorState.hpp"
#include "src/mc/explo/Exploration.hpp"
#include "src/mc/mc_config.hpp"
#include "src/mc/remote/CheckerSide.hpp"
#include "src/mc/remote/mc_protocol.h"
#include "xbt/asserts.h"
#include "xbt/log.h"
#include "xbt/system_error.hpp"

#include <algorithm>
#include <format>
#include <array>
#include <cstring>
#include <fcntl.h>
#include <limits.h>
#include <limits>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <signal.h>
#include <string>
#include <sys/ptrace.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <vector>

XBT_LOG_NEW_DEFAULT_SUBCATEGORY(mc_session, mc, "Model-checker session");
XBT_LOG_EXTERNAL_CATEGORY(mc_global);

namespace simgrid::mc {
std::vector<std::string> master_socket_names;
std::mutex mtx_master_socket_names;

RemoteApp::RemoteApp(const std::vector<char*>& args, const std::string& additionnal_name) : app_args_(args)
{
  master_socket_ = socket(AF_UNIX, SOCK_STREAM, 0);
  xbt_assert(master_socket_ != -1, "Cannot create the master socket: %s", strerror(errno));
  // Not inherited through exec: the started applications do not need it, and a checker that execs itself (as the replay
  // of a data race does to watch its address) gets the same pid, hence the same name, which must not be bound anymore
  xbt_assert(fcntl(master_socket_, F_SETFD, FD_CLOEXEC) != -1, "Cannot set close-on-exec on the master socket: %s",
             strerror(errno));

  master_socket_name = std::format("/tmp/simgrid-mc-{}-{}", getpid(), additionnal_name);
  xbt_assert(master_socket_name.length() < MC_SOCKET_NAME_LEN,
             "The socket name is too long for the affected size, probably because of the tid. Fix Me");

  master_socket_name.resize(MC_SOCKET_NAME_LEN); // truncate socket name if it's too long
  master_socket_name.back() = '\0';              // ensure the data are null-terminated
#ifdef __linux__
  master_socket_name[0] = '\0'; // abstract socket, automatically removed after close
#else
  mtx_master_socket_names.lock();
  unlink(master_socket_name.c_str()); // remove possible stale socket before bind
  if (master_socket_names.empty()) {
    atexit([]() {
      for (auto& master_socket_name : master_socket_names) {
        if (not master_socket_name.empty())
          unlink(master_socket_name.c_str());
        master_socket_name.clear();
      }
    });
  }
  master_socket_names.push_back(master_socket_name);
  mtx_master_socket_names.unlock();
#endif

  struct sockaddr_un serv_addr = {};
  serv_addr.sun_family         = AF_UNIX;
  master_socket_name.copy(serv_addr.sun_path, MC_SOCKET_NAME_LEN);

  xbt_assert(bind(master_socket_, (struct sockaddr*)&serv_addr, sizeof serv_addr) >= 0,
             "Cannot bind the master socket to %c%s: %s.", (serv_addr.sun_path[0] ? serv_addr.sun_path[0] : '@'),
             serv_addr.sun_path + 1, strerror(errno));

  xbt_assert(listen(master_socket_, SOMAXCONN) >= 0, "Cannot listen to the master socket: %s.", strerror(errno));

  if (_sg_mc_restart == "exec") {
    checker_side_ = std::make_unique<simgrid::mc::CheckerSide>(app_args_);
  } else {
    application_factory_ = std::make_unique<simgrid::mc::CheckerSide>(app_args_);
    // The application refuses to fork when it has child processes of its own, even dead ones
    checker_side_ = application_factory_->clone(master_socket_, master_socket_name, restart_wanted());
    if (checker_side_ == nullptr) {
      auto children = application_factory_->get_foreign_children(); // The dead ones are not listed
      XBT_WARN("The application has child processes before its first transition: %s. Each fork of the application "
               "would share them with the others instead of copying them, so the application gets restarted for each "
               "explored trace instead, as with --cfg=model-check/restart:exec.",
               children.empty() ? "(that already exited)" : children.c_str());
      application_factory_->terminate();
      application_factory_.reset();
      _sg_mc_restart                = "exec";
      _sg_mc_cached_states_interval = 0;
      checker_side_                 = std::make_unique<simgrid::mc::CheckerSide>(app_args_);
    }
  }
}

void RemoteApp::restore_checker_side(CheckerSide* from, bool finalize_app)
{
  XBT_DEBUG("Restore the checker side");

  // A clone that finalize_app() restarted at the end of its trace is ready for a restore from the root, and gets
  // finalized for a restore from elsewhere. Otherwise, a clone of the factory restarts in place for a restore from the
  // root; if it refuses, it finalizes, and a new clone is forked below.
  if (restarted_) {
    restarted_ = false;
    if (from == nullptr)
      return;
    checker_side_->finalize(true);
  } else if (from == nullptr && can_restart() && restart_in_place(true))
    return;

  if (checker_side_ and finalize_app)
    checker_side_->finalize(true);
  if (_sg_mc_restart == "exec") {
    // Each application is a child of the checker, which must reap it: otherwise, every explored trace would leave a
    // zombie process until the end of the exploration. An application that was not finalized may still be alive (for
    // instance after reporting a failed assertion), so it is killed first.
    if (checker_side_ and finalize_app)
      checker_side_->handle_waitpid();
    else if (checker_side_)
      checker_side_->terminate();
    checker_side_ = std::make_unique<simgrid::mc::CheckerSide>(app_args_);
  } else if (from == nullptr) {
    checker_side_ = application_factory_->clone(master_socket_, master_socket_name, restart_wanted());
  } else {
    checker_side_ = from->clone(master_socket_, master_socket_name);
  }
  // The factories fork before the application creates any child, so they never refuse
  xbt_assert(checker_side_ != nullptr, "Could not restore the application from a checkpoint");
}
std::unique_ptr<CheckerSide> RemoteApp::clone_checker_side()
{
  xbt_assert(_sg_mc_restart != "exec", "Cannot clone the checker_side with model-check/restart:exec");
  XBT_DEBUG("Clone the checker side, saving an intermediate state");
  auto clone = checker_side_->clone(master_socket_, master_socket_name);
  // A one-way application cannot be cloned. Otherwise, the application refuses when it has child processes of its own,
  // even dead ones: they would not be the children of the clone, which could not wait for them.
  if (clone == nullptr && not checker_side_->get_one_way()) {
    auto children = checker_side_->get_foreign_children(); // The dead ones are not listed
    XBT_WARN("The application has child processes: %s. A checkpoint would share them with the application instead of "
             "copying them. Disabling the checkpoints, as with --cfg=model-check/cached-states-interval:0.",
             children.empty() ? "(that already exited)" : children.c_str());
    _sg_mc_cached_states_interval = 0;
  }
  return clone;
}

unsigned long RemoteApp::get_maxpid() const
{
  // note: we could maybe cache it and count the actor creation on checker side too.
  // But counting correctly accross state checkpoint/restore would be annoying.

  checker_side_->get_channel().send(MessageType::ACTORS_MAXPID);

  const auto* answer = (s_mc_message_int_t*)checker_side_->get_channel().expect_message(
      sizeof(s_mc_message_int_t), MessageType::ACTORS_MAXPID_REPLY, "Could not receive message");

  return answer->value;
}

void RemoteApp::get_actors_status(std::vector<std::optional<ActorState>>& whereto) const
{
  // The messaging happens as follows:
  //
  // CheckerSide                  AppSide
  // send ACTORS_STATUS ---->
  //                    <----- send ACTORS_STATUS_REPLY_COUNT
  //                    <----- send `N` ACTORS_STATUS_REPLY_TRANSITION (s_mc_message_actors_status_one_t)
  //                    <----- send `M` ACTORS_STATUS_REPLY_SIMCALL (s_mc_message_simcall_probe_one_t)
  //
  // Note that we also receive disabled transitions, because the guiding strategies need them to decide what could
  // unlock actors.

  if (not checker_side_->get_one_way()) {
    s_mc_message_actors_status_t msg = {};
    msg.type                         = MessageType::ACTORS_STATUS;
    msg.want_transitions_            = Exploration::need_actor_status_transitions();
    checker_side_->get_channel().send(msg);
  }

  checker_side_->peek_assertion_failure();

  const auto* answer = (s_mc_message_actors_status_answer_t*)checker_side_->get_channel().expect_message(
      sizeof(s_mc_message_actors_status_answer_t), MessageType::ACTORS_STATUS_REPLY_COUNT, "Could not receive message");
  const int actor_count = answer->count; // The value is not stable in the buffer because if the buffer gets empty,
                                         // buffer_in_next_ is set to 0 to avoid memcpy() when reaching the buffer end

  // Message sanity checks
  xbt_assert(actor_count >= 0, "Received an ACTORS_STATUS_REPLY_COUNT message with an actor count of '%d' < 0",
             actor_count);

  if (actor_count > 0) {
    size_t size           = actor_count * sizeof(s_mc_message_actors_status_one_t);
    auto [more_data, got] = checker_side_->get_channel().receive(size);
    if (not more_data)
      checker_side_->get_channel().peer_closed("Could not receive the actor statuses");
    // Copy data away, just in case the buffer decides to move data
    auto* status = (s_mc_message_actors_status_one_t*)alloca(actor_count * sizeof(s_mc_message_actors_status_one_t));
    memcpy(status, got, actor_count * sizeof(s_mc_message_actors_status_one_t));

    for (int i = 0; i < actor_count; i++) {
      const auto& actor = status[i];

      if (actor.aid >= whereto.size())
        whereto.resize(actor.aid + 1);

      std::vector<TransitionPtr> actor_transitions;

      if (Exploration::need_actor_status_transitions()) {
        int n_transitions = actor.max_considered;
        for (int times_considered = 0; times_considered < n_transitions; times_considered++) {
          actor_transitions.emplace_back(
              deserialize_transition(actor.aid, times_considered, checker_side_->get_channel()));
        }
        XBT_DEBUG("Received %zu transitions for actor %d. The first one is %s", actor_transitions.size(), actor.aid,
                  (actor_transitions.size() > 0 ? actor_transitions[0]->to_string().c_str() : "null"));
      } else {
        XBT_DEBUG("No need for the actor transitions today");
      }

      whereto[actor.aid].emplace(actor.aid, actor.enabled, actor.max_considered, std::move(actor_transitions));
    }
  }
  checker_side_->on_actors_status_received();
  XBT_DEBUG("Done receiving ACTORS_STATUS_REPLY");
  for (auto state : whereto) {
    if (state.has_value())
      XBT_DEBUG("Actor %d is %s, %s/%s/%s considered %u/%u with %zu transitions", state.value().get_aid().c_val(),
                state.value().is_enabled() ? "enabled" : "disabled", state.value().is_todo() ? "todo" : "-",
                state.value().is_done() ? "done" : "-", state.value().is_unknown() ? "unknown" : "-",
                state.value().get_times_considered(), state.value().get_max_considered(),
                state.value().get_enabled_transitions().size());
  }
}

void RemoteApp::display_deadlock() const
{
  // The application stopped before the last transition of its sequence if it was disabled: read its WAITING message
  if (checker_side_->get_one_way())
    checker_side_->terminate_one_way();

  xbt_assert(checker_side_->get_channel().send(MessageType::DISPLAY_DEADLOCK) == 0,
             "Could not ask the application to display its deadlock");
  checker_side_->get_channel().expect_message(sizeof(s_mc_message_t), MessageType::DISPLAY_DEADLOCK_REPLY,
                                              "Could not receive answer to DISPLAY_DEADLOCK");

  auto* explo = Exploration::get_instance();
  XBT_CINFO(mc_global, "Counter-example execution trace:");
  for (auto const& frame : explo->get_textual_trace())
    XBT_CINFO(mc_global, "  %s", frame.c_str());
  XBT_INFO("You can debug the problem (and see the whole details) by rerunning it through simgrid-mc with the same "
           "options, adding --cfg=model-check/replay:'%s'",
           explo->get_record_trace().to_string().c_str());
  explo->log_state();
}

void RemoteApp::wait_for_requests()
{
  checker_side_->wait_for_requests();
}

Transition* RemoteApp::handle_simcall(Aid aid, int times_considered, bool new_transition) const
{
  XBT_DEBUG("Handle simcall of pid %d (time considered: %d; %s)", aid.c_val(), times_considered,
            (new_transition ? "newly considered -- not replay" : "replay"));

  return checker_side_->handle_simcall(aid, times_considered, new_transition);
}

std::vector<smemory::Location>
RemoteApp::replay_sequence(const std::deque<std::pair<Aid, time_considered_t>>& to_replay,
                           const std::deque<std::pair<Aid, time_considered_t>>& to_replay_and_actor_status,
                           unsigned long start_depth, bool then_one_way, bool debug, uintptr_t location,
                           const State* one_way_start)
{
  return checker_side_->handle_replay(to_replay, to_replay_and_actor_status, start_depth, then_one_way, debug, location,
                                      one_way_start);
}

bool RemoteApp::restart_wanted() const
{
  // The snapshot of each clone is wasted if it cannot restart: give up when most of the first restarts are refused
  return _sg_mc_restart == "reuse" && (restarts_asked_ < 10 || 2 * restarts_refused_ <= restarts_asked_);
}

bool RemoteApp::can_restart() const
{
  return restart_wanted() && application_factory_ != nullptr && checker_side_ != nullptr &&
         checker_side_->can_restart_from(application_factory_.get());
}

bool RemoteApp::restart_in_place(bool terminate_asap)
{
  restarts_asked_++;
  if (checker_side_->restart(terminate_asap)) {
    XBT_VERB("The application restarted in place");
    return true;
  }
  restarts_refused_++;
  XBT_VERB("The application refused to restart in place");
  if (not restart_wanted())
    XBT_VERB("%u restarts refused out of %u: stop restarting the clones in place", restarts_refused_, restarts_asked_);
  return false;
}

void RemoteApp::finalize_app(bool terminate_asap)
{
  // Restart the clone right away, for the next trace: if it refuses, it finalizes with its post-mortem analysis now,
  // as without model-check/restart:reuse (the exploration may end here)
  if (not terminate_asap && can_restart()) {
    restarted_ = restart_in_place(false);
    return;
  }
  XBT_DEBUG("Finalize the application");
  checker_side_->finalize(terminate_asap);
}

} // namespace simgrid::mc
