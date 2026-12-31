/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* A thread publishes some data through a flag, and another one reads the data if it sees the flag set. Whether the
 * write of the data happens before its read depends on the memory orders of the flag accesses (C++20 rules):
 *  - relaxed: the store and the load of the flag order nothing, so the data races;
 *  - sequence: a third thread changes the flag from 1 to 2 with a relaxed compare-and-swap, so between the release
 *    store and the acquire load if the reader sees 2. That read-modify-write continues the release sequence of the
 *    store, so the data does not race;
 *  - broken: the third thread stores the flag with a relaxed plain store instead. That ends the release sequence, so
 * the data races. */

#include <pthread.h>
#include <stdatomic.h>
#include <string.h>

int data;
atomic_int flag;
static int scenario; // 0: relaxed, 1: sequence, 2: broken

static void* writer(void* arg)
{
  data = 42;
  atomic_store_explicit(&flag, 1, scenario == 0 ? memory_order_relaxed : memory_order_release);
  return NULL;
}

static void* middle(void* arg)
{
  int expected = 1;
  if (scenario == 1)
    atomic_compare_exchange_strong_explicit(&flag, &expected, 2, memory_order_relaxed, memory_order_relaxed);
  else if (scenario == 2 && atomic_load_explicit(&flag, memory_order_relaxed) == 1)
    atomic_store_explicit(&flag, 3, memory_order_relaxed);
  return NULL;
}

static void* reader(void* arg)
{
  if (atomic_load_explicit(&flag, scenario == 0 ? memory_order_relaxed : memory_order_acquire) != 0)
    return (void*)(long)data;
  return NULL;
}

int main(int argc, char* argv[])
{
  scenario = strcmp(argv[1], "relaxed") == 0 ? 0 : strcmp(argv[1], "sequence") == 0 ? 1 : 2;
  pthread_t t1;
  pthread_t t2;
  pthread_t t3;
  pthread_create(&t1, NULL, writer, NULL);
  if (scenario != 0)
    pthread_create(&t3, NULL, middle, NULL);
  pthread_create(&t2, NULL, reader, NULL);
  pthread_join(t1, NULL);
  if (scenario != 0)
    pthread_join(t3, NULL);
  pthread_join(t2, NULL);
  return 0;
}
