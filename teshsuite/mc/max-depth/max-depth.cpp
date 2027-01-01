/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Two actors take a mutex in turns, so that the traces are longer than the model-check/max-depth given in the tesh
 * file: BeFS must end each trace at that depth, then go on with the other traces, instead of backtracking to the
 * state that it has just cut. */

#include <simgrid/s4u.hpp>

namespace sg4 = simgrid::s4u;

static void worker(sg4::MutexPtr mutex)
{
  for (int i = 0; i < 3; i++) {
    mutex->lock();
    mutex->unlock();
  }
}

int main(int argc, char* argv[])
{
  sg4::Engine e(&argc, argv);
  e.load_platform(argv[1]);
  auto mutex = sg4::Mutex::create();
  for (int i = 0; i < 2; i++)
    e.host_by_name("Tremblay")->add_actor("worker", worker, mutex);
  e.run();
  return 0;
}
