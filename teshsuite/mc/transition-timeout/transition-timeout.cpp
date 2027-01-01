/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* An actor that loops forever without reaching its next transition: the model checker must stop the exploration once
 * model-check/transition-timeout is exceeded, instead of waiting forever. */

#include <simgrid/s4u.hpp>

namespace sg4 = simgrid::s4u;

static void looper(sg4::MutexPtr mutex)
{
  mutex->lock();
  mutex->unlock();
  // volatile, so that the compiler keeps the loop: an infinite loop without side effect is undefined behavior, which
  // clang removes, and so would it with a local std::atomic that nobody else can see
  volatile bool forever = true; // NOSONAR
  while (forever) {
    // spin until this actor gets killed by the timeout
  }
}

int main(int argc, char* argv[])
{
  sg4::Engine e(&argc, argv);
  e.load_platform(argv[1]);
  e.host_by_name("Tremblay")->add_actor("looper", looper, sg4::Mutex::create());
  e.run();
  return 0;
}
