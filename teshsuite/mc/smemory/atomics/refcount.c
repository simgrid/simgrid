/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Correct program: two threads share an object through an atomic reference count, and the last one to drop its
 * reference frees the object.
 *
 * Each thread reads the object before dropping its reference, and the acq_rel decrements order these reads before the
 * free, whichever thread frees. No race must be reported: this needs the atomics to synchronize the threads. */

#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>

struct object {
  atomic_int refcount;
  int data;
};

struct object* shared;

static void* user(void* arg)
{
  struct object* object = shared;
  int data              = object->data;
  if (atomic_fetch_sub_explicit(&object->refcount, 1, memory_order_acq_rel) == 1)
    free(object);
  return (void*)(long)data;
}

int main()
{
  shared = malloc(sizeof(struct object));
  atomic_init(&shared->refcount, 2);
  shared->data = 42;
  pthread_t t1;
  pthread_t t2;
  pthread_create(&t1, NULL, user, NULL);
  pthread_create(&t2, NULL, user, NULL);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  return 0;
}
