/* Copyright (c) 2027. The SimGrid Team. All rights reserved.               */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Each trace must start from the memory of the clone when it was forked, even when the clone is restored in place
 * (model-check/restart-clones). The workers change a global variable and a heap object, and leak memory that calloc()
 * must see zeroed in the next trace. With "grow", a worker grows the heap, which the clone must shrink back when
 * restarting. With "map", a worker maps anonymous memory and creates an actor (whose stack is mapped as well), which
 * the clone must unmap when restarting. With "open", a worker leaks a file descriptor: the clone must refuse to
 * restart, and the checker forks a new one. */

#include <simgrid/s4u.hpp>

#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sys/mman.h>
#include <vector>

XBT_LOG_NEW_DEFAULT_CATEGORY(restart_clones, "Messages specific to this test");

static int global_counter;       // In .bss
static std::vector<int>* visits; // In the heap
static bool grow_heap = false;
static char* volatile grown; // The compiler may drop a malloc() whose result does not escape
static bool map_memory = false;
static bool open_file  = false;

static void worker(simgrid::s4u::MutexPtr mutex, int id)
{
  // The first transition: what comes before is done once, by the application factory
  mutex->lock();

  auto* fresh = static_cast<int*>(calloc(4096, sizeof(int))); // Leaked on purpose, to dirty the heap
  for (int i = 0; i < 4096; i++)
    xbt_assert(fresh[i] == 0, "calloc() returned memory dirtied by a previous trace");
  memset(fresh, 0xff, 4096 * sizeof(int));

  if (grow_heap && id == 1)
    for (int i = 0; i < 5; i++) { // 100 MB in blocks small enough to come from the heap, leaked on purpose
      grown                 = static_cast<char*>(malloc(20 << 20));
      grown[(20 << 20) - 1] = 1;
    }
  if (map_memory && id == 1) {
    void* mem = mmap(nullptr, 1 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); // Leaked on purpose
    xbt_assert(mem != MAP_FAILED);
    static_cast<char*>(mem)[0] = 1;
    simgrid::s4u::this_actor::get_host()->add_actor("helper", [] {});
  }
  if (open_file && id == 1)
    xbt_assert(open("/dev/null", O_RDONLY) >= 0); // Leaked on purpose, so that the clone cannot restart

  global_counter++;
  visits->push_back(id);
  xbt_assert(global_counter == static_cast<int>(visits->size()) && global_counter <= 2,
             "State leaked from a previous trace: counter %d, %zu visits", global_counter, visits->size());
  mutex->unlock();
}

int main(int argc, char* argv[])
{
  simgrid::s4u::Engine e(&argc, argv);
  xbt_assert(argc > 1, "Usage: %s platform_file [grow|map|open]", argv[0]);
  grow_heap  = argc > 2 && strcmp(argv[2], "grow") == 0;
  map_memory = argc > 2 && strcmp(argv[2], "map") == 0;
  open_file  = argc > 2 && strcmp(argv[2], "open") == 0;
  e.load_platform(argv[1]);
  visits = new std::vector<int>();

  auto mutex = simgrid::s4u::Mutex::create();
  e.host_by_name("Tremblay")->add_actor("worker1", worker, mutex, 1);
  e.host_by_name("Jupiter")->add_actor("worker2", worker, mutex, 2);
  e.run();
  delete visits;
  return 0;
}
