/* Copyright (c) 2015-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_PROTOCOL_H
#define SIMGRID_MC_PROTOCOL_H

#ifdef __cplusplus

#include "src/mc/api/Aid.hpp"
#include "xbt/utility.hpp"

#include <array>
#include <cstdint>
#include <sys/un.h>

// ***** Messages
namespace simgrid::mc {

XBT_DECLARE_ENUM_CLASS(MessageType, NONE, FORK, FORK_REPLY, WAIT_CHILD, WAIT_CHILD_REPLY, CONTINUE, DISPLAY_DEADLOCK,
                       DISPLAY_DEADLOCK_REPLY, WAITING, SIMCALL_EXECUTE, SIMCALL_EXECUTE_REPLY, ASSERTION_FAILED,
                       ACTORS_STATUS, ACTORS_STATUS_REPLY_COUNT, ACTORS_STATUS_REPLY_SIMCALL,
                       ACTORS_STATUS_REPLY_TRANSITION, ACTORS_MAXPID, ACTORS_MAXPID_REPLY, FINALIZE, FINALIZE_REPLY,
                       REPLAY, GO_ONE_WAY, RESTART, RESTART_REPLY);
} // namespace simgrid::mc

constexpr unsigned MC_MESSAGE_LENGTH  = 1 * 1024 * 1024;
constexpr unsigned MC_SOCKET_NAME_LEN = sizeof(sockaddr_un::sun_path);
/* The answer of the application to FORK, instead of the pid of its clone, when it has child processes of its own, that
 * a clone would not inherit */
constexpr uint64_t MC_FORK_REFUSED = UINT64_MAX;

/** Basic structure for a MC message
 *
 *  The current version of the client/server protocol sends C structures over `AF_UNIX`
 *  `SOCK_SEQPACKET` sockets. This means that the protocol is ABI/architecture specific:
 *  we currently can't model-check a x86 process from a x86_64 process.
 *
 *  Moreover the protocol is not stable. The same version of the library should be used
 *  for the client and the server.
 */

/* Basic structure: all message start with a message type */
struct s_mc_message_t {
  simgrid::mc::MessageType type;
};

struct s_mc_message_int_t {
  simgrid::mc::MessageType type;
  uint64_t value;
};
/* Client->Server */

/* Server -> client */
struct s_mc_message_fork_t {
  simgrid::mc::MessageType type;
  std::array<char, MC_SOCKET_NAME_LEN> socket_name;
  bool snapshot; // Whether the clone saves its memory when it starts, to be restarted in place later
};

struct s_mc_message_simcall_execute_t {
  simgrid::mc::MessageType type;
  simgrid::mc::Aid::storage_type aid_;
  int times_considered_;
  bool want_transition;
};
struct s_mc_message_simcall_execute_answer_t {
  simgrid::mc::MessageType type;
  simgrid::mc::Aid::storage_type aid;
};

struct s_mc_message_actors_status_t {
  simgrid::mc::MessageType type;
  bool want_transitions_;
};

struct s_mc_message_actors_status_answer_t {
  simgrid::mc::MessageType type;
  int count;
};

/* With the pct strategy, what the application needs to choose the next transitions as the checker would do (see the
 * namespace pct in Strategy.hpp): the parameters, the depth of the state where it starts choosing, and the actors whose
 * priority dropped on the path to that state */
constexpr unsigned MC_PCT_MAX_LOWERED = 15; // pct-depth is at most MC_PCT_MAX_LOWERED + 1
struct s_mc_pct_t {
  uint64_t seed;
  uint64_t bug_depth;
  int64_t steps;
  uint64_t state_depth;
  uint32_t lowered_count;
  std::array<simgrid::mc::Aid::storage_type, MC_PCT_MAX_LOWERED> lowered_aid;
  std::array<uint32_t, MC_PCT_MAX_LOWERED> lowered_priority;
};

struct s_mc_message_one_way_t {
  simgrid::mc::MessageType type;
  bool want_transitions;
  bool is_random;
  int random_seed;
  bool is_pct;
  s_mc_pct_t pct;
};

struct s_mc_message_replay_t {
  simgrid::mc::MessageType type;
  bool debug;
  uintptr_t watch;
  uint64_t length;
  bool then_one_way; // Whether to go one way at the end of the replay
  s_mc_message_one_way_t one_way;
};

struct s_mc_message_actors_status_one_t { // an array of `s_mc_message_actors_status_one_t[count]` is sent right after
                                          // after a `s_mc_message_actors_status_answer_t`
  simgrid::mc::MessageType type;
  simgrid::mc::Aid::storage_type aid;
  bool enabled;
  int max_considered;
};

#endif // __cplusplus
#endif
