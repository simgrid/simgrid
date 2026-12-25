/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

#include "src/3rd-party/catch.hpp"
#include "src/mc/remote/Channel.hpp"

#include <stdexcept>
#include <sys/socket.h>

using simgrid::mc::Channel;
using simgrid::mc::MessageType;

TEST_CASE("Channel: the on_peer_closed callback runs when the peer closes while data is expected", "[Channel]")
{
  int sockets[2];
  REQUIRE(socketpair(AF_UNIX, SOCK_STREAM, 0, sockets) == 0);
  Channel channel(sockets[0]);
  channel.on_peer_closed([] { throw std::runtime_error("peer closed"); });

  SECTION("unpack with no data at all")
  {
    close(sockets[1]);
    REQUIRE_THROWS_AS(channel.unpack<int>(), std::runtime_error);
  }

  SECTION("unpack with only a part of the data")
  {
    char half[2] = {1, 2};
    REQUIRE(write(sockets[1], half, sizeof half) == sizeof half);
    close(sockets[1]);
    REQUIRE_THROWS_AS(channel.unpack<int>(), std::runtime_error);
  }

  SECTION("unpack when the peer did not read everything")
  {
    REQUIRE(channel.send(MessageType::CONTINUE) == 0);
    close(sockets[1]);
    REQUIRE_THROWS_AS(channel.unpack<int>(), std::runtime_error);
  }

  SECTION("unpack a string")
  {
    close(sockets[1]);
    REQUIRE_THROWS_AS(channel.unpack<std::string>(), std::runtime_error);
  }

  SECTION("expect_message")
  {
    close(sockets[1]);
    REQUIRE_THROWS_AS(channel.expect_message(sizeof(s_mc_message_t), MessageType::WAITING, "No WAITING"),
                      std::runtime_error);
  }
}
