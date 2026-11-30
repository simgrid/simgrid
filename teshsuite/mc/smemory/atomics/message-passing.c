/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Correct program: a thread publishes some data through a flag stored with release, and another thread reads the data
 * only if it loads the flag with acquire and sees it set.
 *
 * The exploration must try both orders of the two atomics (the reader sees the flag or not), and no race must be
 * reported in any of them: the release and the acquire order the write of the data before its read. */

#include <pthread.h>
#include <stdatomic.h>

int data;
atomic_int flag;

static void* writer(void* arg)
{
  data = 42;
  atomic_store_explicit(&flag, 1, memory_order_release);
  return NULL;
}

static void* reader(void* arg)
{
  if (atomic_load_explicit(&flag, memory_order_acquire))
    return (void*)(long)data;
  return NULL;
}

int main()
{
  pthread_t t1;
  pthread_t t2;
  pthread_create(&t1, NULL, writer, NULL);
  pthread_create(&t2, NULL, reader, NULL);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  return 0;
}
