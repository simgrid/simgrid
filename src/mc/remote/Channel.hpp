/* Copyright (c) 2015-2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#ifndef SIMGRID_MC_CHANNEL_HPP
#define SIMGRID_MC_CHANNEL_HPP

#include "src/mc/remote/mc_protocol.h"
#include "xbt/asserts.h"
#include "xbt/sysdep.h"

#include <cstddef>
#include <functional>
#include <string>
#include <type_traits>
#include <unistd.h>

namespace simgrid::mc {

/** A channel for exchanging messages between model-checker and model-checked app
 *
 *  This abstracts away the way the messages are transferred. Currently, they
 *  are sent over a (connected) `SOCK_SEQPACKET` socket.
 */
class Channel {
  int socket_ = -1;
  template <class M> static constexpr bool messageType() { return std::is_class_v<M> && std::is_trivial_v<M>; }
  char buffer_in_[MC_MESSAGE_LENGTH];
  size_t buffer_in_next_ = 0;
  size_t buffer_in_size_ = 0;
  char buffer_out_[MC_MESSAGE_LENGTH];
  size_t buffer_out_size_ = 0;
  // When set, what is sent is received by this channel of the same process, without any socket
  Channel* loopback_ = nullptr;
  std::string loopback_data_; // Received through the loopback, not copied in buffer_in_ yet
  std::function<void()> on_peer_closed_;

public:
  Channel() = default;
  explicit Channel(int sock) : socket_(sock) {}
  /** Sends everything to the given channel of the same process. Unlike a socket, it does not block when the data
   * exceeds some capacity, so a single thread can send a whole message before receiving it. */
  void connect_loopback(Channel& receiver) { loopback_ = &receiver; }
  /** Sets what to do when the peer closed the connection while data was expected, e.g. to report its crash */
  void on_peer_closed(std::function<void()> cb) { on_peer_closed_ = std::move(cb); }
  /** Runs the on_peer_closed callback, then dies with the given message if the callback returned */
  [[noreturn]] void peer_closed(const char* error_msg) const;
  Channel(int sock, Channel const& other);
  ~Channel();

  // No copy:
  Channel(Channel const&) = delete;
  Channel& operator=(Channel const&) = delete;

  size_t get_out_free_size() const { return MC_MESSAGE_LENGTH - buffer_out_size_; }
  // Send
  int send(const void* message, size_t size);
  int send(MessageType type)
  {
    s_mc_message_t message = {type};
    return this->send(&message, sizeof(message));
  }
  /** @brief Send a message; returns 0 on success or errno on failure */
  template <class M> typename std::enable_if_t<messageType<M>(), int> send(M const& m)
  {
    return this->send(&m, sizeof(M));
  }

  // Pack (delayed send)
  template <class T> void pack(T data) { pack(&data, sizeof(T)); }
  void pack(const void* message, size_t size); // queue something for later emission
  int send();                                  // Send everything that was packed

  // Receive
  std::pair<bool, void*> receive(size_t size);
  template <class T> T unpack()
  {
    auto [more, got] = receive(sizeof(T));
    if (not more)
      peer_closed("Could not unpack data");
    return *(T*)got;
  }

  void* expect_message(size_t size, MessageType type, const char* error_msg);

  // Peek (receive without consuming)
  std::pair<bool, void*> peek(size_t size);

  // Write the type of the next message in the reference parameter, and return false if no message is to be read (socket
  // closed by peer)
  std::pair<bool, MessageType> peek_message_type();
  void reinject(const char* data, size_t size);
  bool has_pending_data() const { return buffer_in_size_ != 0; }

  // Socket handling
  int get_socket() const { return socket_; }
  void reset_socket(int socket)
  {
    if (socket_ != -1)
      close(socket_);
    socket_ = socket;
  }
};

template <> void Channel::pack<std::string>(std::string str);
template <> std::string Channel::unpack<std::string>();

} // namespace simgrid::mc

#endif
