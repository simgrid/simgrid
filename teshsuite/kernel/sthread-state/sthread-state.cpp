/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* sthread is enabled in the application, and disabled within SimGrid. Check that each actor gets its own state back
 * when it resumes, while the other actors are blocked in the other state. */

#include "simgrid/s4u.hpp"
#include "src/sthread/sthread.h"

#include <cstdio>
#include <format>

namespace sg4 = simgrid::s4u;

static int failures = 0;

static void check(bool expected, const char* where)
{
  if ((sthread_is_enabled() != 0) == expected)
    return;
  failures++;
  printf("%s: sthread is %s %s\n", sg4::this_actor::get_cname(), expected ? "disabled" : "enabled", where);
}

static void worker(double delay)
{
  check(true, "when the actor starts");
  for (int i = 0; i < 10; i++) {
    sg4::this_actor::sleep_for(delay);
    check(true, "in the application");

    const sthread_pause_guard guard;
    sg4::this_actor::sleep_for(delay);
    check(false, "within SimGrid");
  }
  check(true, "after the last call");
}

int main(int argc, char** argv)
{
  sg4::Engine e(&argc, argv);
  auto* zone = e.get_netzone_root();
  auto* host = zone->add_host("host", 1e9);
  zone->seal();

  for (double delay : {1., 1., 2., 3.}) // The two first ones always run in the same scheduling rounds
    host->add_actor(std::format("worker {}", static_cast<int>(delay)), worker, delay);
  e.run();
  check(false, "in maestro");

  printf("%d failures\n", failures);
  return failures > 0;
}
