/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Buggy program: two threads increment a counter with an atomic load followed by an atomic store, instead of a single
 * read-modify-write. If both load before either stores, an increment is lost.
 *
 * There is no data race, as every access to the counter is atomic. The bug only shows in the orders where the loads of
 * both threads come before their stores, so the exploration must reverse the atomics of the two threads to find it. */

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>

atomic_int counter;

static void* incrementer(void* arg)
{
  int value = atomic_load(&counter);
  atomic_store(&counter, value + 1);
  return NULL;
}

int main()
{
  pthread_t t1;
  pthread_t t2;
  pthread_create(&t1, NULL, incrementer, NULL);
  pthread_create(&t2, NULL, incrementer, NULL);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  if (atomic_load(&counter) != 2)
    abort();
  return 0;
}
