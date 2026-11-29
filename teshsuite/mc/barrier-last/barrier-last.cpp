/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Barrier::wait() must return true to exactly one actor of each round, also when the model checker explores the
 * interleavings: sthread relies on it to return PTHREAD_BARRIER_SERIAL_THREAD from pthread_barrier_wait(). */

#include <simgrid/s4u.hpp>

namespace sg4 = simgrid::s4u;

constexpr int actor_count = 3;
constexpr int round_count = 2;
static int last_count[round_count];

static void worker(sg4::BarrierPtr barrier)
{
  for (int round = 0; round < round_count; round++) {
    if (barrier->wait())
      last_count[round]++;
    barrier->wait(); // All actors counted themselves
    xbt_assert(last_count[round] == 1, "Round %d: %d actors were the last to arrive instead of 1", round,
               last_count[round]);
  }
}

int main(int argc, char* argv[])
{
  sg4::Engine e(&argc, argv);
  e.load_platform(argv[1]);
  auto barrier = sg4::Barrier::create(actor_count);
  for (int i = 0; i < actor_count; i++)
    e.host_by_name("Tremblay")->add_actor("worker", worker, barrier);
  e.run();
  return 0;
}
