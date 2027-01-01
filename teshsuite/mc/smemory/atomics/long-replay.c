/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* A thread does many atomic loads before a store that races with another thread, so that reversing this race replays
 * a long prefix. The replay sends back the location of each replayed atomic, which must not overflow the buffer of the
 * channel between the application and the checker. */

#include <pthread.h>
#include <stdatomic.h>

atomic_int mine;
atomic_int shared;

static void* looper(void* arg)
{
  for (int i = 0; i < 50000; i++)
    (void)atomic_load_explicit(&mine, memory_order_relaxed);
  atomic_store(&shared, 1);
  return arg;
}

static void* storer(void* arg)
{
  atomic_store(&shared, 2);
  return arg;
}

int main(void)
{
  pthread_t t1;
  pthread_t t2;
  pthread_create(&t1, NULL, looper, NULL);
  pthread_create(&t2, NULL, storer, NULL);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  return 0;
}
