/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Racy program: the main thread hands a heap block to a worker thread, and frees it without waiting for the worker. */

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

struct task {
  int id;
  double value;
};

static void* worker(void* arg)
{
  struct task* task = arg;
  printf("Task %d: %f\n", task->id, task->value);
  return NULL;
}

int main()
{
  pthread_t thread;
  struct task* task = malloc(sizeof(struct task));
  task->id          = 1;
  task->value       = 3.14;
  pthread_create(&thread, NULL, worker, task);
  free(task); /* Bug: the worker may still be using the task. Free it after pthread_join() instead. */
  pthread_join(thread, NULL);
  return 0;
}
