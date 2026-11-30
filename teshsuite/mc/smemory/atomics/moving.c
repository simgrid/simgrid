/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Program that does not allocate the same blocks in all its processes: the first process creates a directory, and the
 * next ones, which find it, allocate an extra block before the atomic counter. The counter is thus not the same
 * allocation of main in the process that first explores the atomic store of main and in the processes that replay it
 * after a backtrack. The model checker must stop with an error rather than mix the locations of different processes. */

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

atomic_int* counter;

static void* incrementer(void* arg)
{
  atomic_fetch_add(counter, 1);
  return NULL;
}

int main(int argc, char* argv[])
{
  char marker[4096];
  snprintf(marker, sizeof marker, "%s.marker", argv[0]);
  void* extra = mkdir(marker, 0700) == 0 ? NULL : malloc(16);
  counter     = malloc(sizeof(atomic_int));
  atomic_store(counter, 0);
  pthread_t t1;
  pthread_t t2;
  pthread_create(&t1, NULL, incrementer, NULL);
  pthread_create(&t2, NULL, incrementer, NULL);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  free(counter);
  free(extra);
  return 0;
}
