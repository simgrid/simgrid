/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Correct program checking the dependency between atomics through the number of traces that DPOR explores. Two threads
 * run the scenario given on the command line:
 *  - loads:     both load the same variable. Two reads are independent: a single trace.
 *  - disjoint:  both increment their own variable. Distinct addresses are independent: a single trace.
 *  - same:      both increment the same variable: two traces, one per order of the increments.
 *  - overlap:   one stores 8 bytes, the other stores 4 of them with a narrower atomic: two traces. */

#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

union {
  _Atomic uint64_t whole;
  _Atomic uint32_t halves[2];
} shared;
atomic_int counters[2];
const char* scenario;

static void* worker(void* arg)
{
  long id = (long)arg;
  if (strcmp(scenario, "loads") == 0)
    return (void*)(long)atomic_load(&counters[0]);
  if (strcmp(scenario, "disjoint") == 0)
    atomic_fetch_add(&counters[id], 1);
  else if (strcmp(scenario, "same") == 0)
    atomic_fetch_add(&counters[0], 1);
  else if (id == 0)
    atomic_store(&shared.whole, 1);
  else
    atomic_store(&shared.halves[1], 1);
  return NULL;
}

int main(int argc, char* argv[])
{
  if (argc < 2) {
    fprintf(stderr, "Usage: %s loads|disjoint|same|overlap\n", argv[0]);
    return 1;
  }
  scenario = argv[1];
  pthread_t t1;
  pthread_t t2;
  pthread_create(&t1, NULL, worker, (void*)0);
  pthread_create(&t2, NULL, worker, (void*)1);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  return 0;
}
