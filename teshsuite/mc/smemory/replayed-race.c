/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* The main thread and the worker write the same byte, whose position depends on the pid: each process of the
 * exploration writes another byte. The worker only writes it if it takes the mutex before the main thread, so the race
 * is not in the first explored trace. It is in the trace where the exploration reorders the two critical sections, and
 * where the write of the main thread is done by a replayed transition (the lock of the other mutex). */

#include <pthread.h>
#include <unistd.h>

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t other = PTHREAD_MUTEX_INITIALIZER;
static char bytes[4096];
static int main_locked;

static void* worker(void* arg)
{
  pthread_mutex_lock(&mutex);
  int write = !main_locked;
  pthread_mutex_unlock(&mutex);
  if (write)
    bytes[getpid() % sizeof(bytes)] = 2;
  return arg;
}

int main(void)
{
  pthread_t thread;
  pthread_create(&thread, NULL, worker, NULL);
  bytes[getpid() % sizeof(bytes)] = 1;
  pthread_mutex_lock(&other);
  pthread_mutex_unlock(&other);
  pthread_mutex_lock(&mutex);
  main_locked = 1;
  pthread_mutex_unlock(&mutex);
  pthread_join(thread, NULL);
  return 0;
}
