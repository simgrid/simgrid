/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* A correctly synchronized program where a block freed by a thread could be reused by another one, as in test79 of
 * data-race-test. The releaser removes the block from the shared variable under the mutex, then writes and frees it
 * after unlocking (no other thread can reach it anymore). The allocator allocates a block of the same size under the
 * mutex and writes it. All the threads of sthread share the cache of the allocator, which could return the freed
 * block to the allocator. The race detector applies the free when the releaser exits, after the allocation: the free
 * must not race with the writes of the new block. */

#include <pthread.h>
#include <stdlib.h>

#define BLOCK_SIZE 1000 /* Not a size that SimGrid allocates in between */

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static char* shared;

static void* allocator(void* arg)
{
  pthread_mutex_lock(&mutex);
  if (shared == NULL) {
    shared    = malloc(BLOCK_SIZE);
    shared[0] = 1;
  }
  pthread_mutex_unlock(&mutex);
  return arg;
}

static void* releaser(void* arg)
{
  pthread_mutex_lock(&mutex);
  char* block = shared;
  shared      = NULL;
  pthread_mutex_unlock(&mutex);
  if (block != NULL) {
    block[0] = 0;
    free(block);
  }
  return arg;
}

int main(void)
{
  shared = malloc(BLOCK_SIZE);
  pthread_t threads[2];
  pthread_create(&threads[0], NULL, allocator, NULL); // Created first, to run first after the unlock of the releaser
  pthread_create(&threads[1], NULL, releaser, NULL);
  pthread_join(threads[0], NULL);
  pthread_join(threads[1], NULL);
  free(shared);
  return 0;
}
