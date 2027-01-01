/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Two threads write a thread-local variable of a library that the program loads with dlopen() after its first memory
 * access, when the race detector has already computed where the thread-local storage is. Each real thread has its own
 * copy of the variable, so there is no data race: the detector must see the block of the new library. */

#include <dlfcn.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

static void (*set_mine)(int);
static int started; // Written before the library is loaded

static void* worker(void* arg)
{
  set_mine((int)(long)arg);
  return NULL;
}

int main(int argc, char* argv[])
{
  started      = argc;
  void* handle = dlopen(argv[1], RTLD_NOW);
  if (handle == NULL) {
    fprintf(stderr, "Cannot load %s: %s\n", argv[1], dlerror());
    return 1;
  }
  set_mine = (void (*)(int))dlsym(handle, "set_mine");

  pthread_t t1;
  pthread_t t2;
  pthread_create(&t1, NULL, worker, (void*)1);
  pthread_create(&t2, NULL, worker, (void*)2);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  return 0;
}
