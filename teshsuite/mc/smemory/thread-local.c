/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Two threads write errno and a thread-local variable, without synchronization. Each real thread has its own copy of
 * them, so there is no data race. sthread runs all the threads on one system thread, whose thread-local storage they
 * share: the race detector must not report their accesses. */

#include <errno.h>
#include <pthread.h>

static _Thread_local int mine;

static void* worker(void* arg)
{
  errno = (int)(long)arg;
  mine  = (int)(long)arg;
  return NULL;
}

int main(void)
{
  pthread_t t1;
  pthread_t t2;
  pthread_create(&t1, NULL, worker, (void*)1);
  pthread_create(&t2, NULL, worker, (void*)2);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  return 0;
}
