/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* A thread retries a trylock on a mutex that another thread holds for a while (see model-check/spin-trylock):
 *  - spin: it does nothing else in its loop but take and release a second mutex, so its iterations change nothing. The
 *          exploration tree is infinite unless the spin is turned into a wait for the mutex;
 *  - bounded: it also counts its attempts in a global variable, and gives up after 3 of them. Its iterations change
 *             that variable, so they are not taken for a spin, and the traces where it gives up are explored;
 *  - sleep: same as spin, but it sleeps between its attempts, which changes nothing under the model checker;
 *  - pair: two threads spin on the mutex, sleeping between their attempts. Waiting with a lock and an unlock would make
 *          the trylock of the other one fail, which then waits the same way, forever: they keep the mutex instead;
 *  - flag: it also stops when the owner sets a flag under the second mutex, and the owner never releases the first
 *          one. When the spin is turned into a wait before the flag is set, the wait never ends: the deadlock does not
 *          exist in the program, and its report says so. */

#include <pthread.h>
#include <string.h>
#include <unistd.h>

static pthread_mutex_t outer = PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t inner = PTHREAD_MUTEX_INITIALIZER;
static int data;
static int attempts;
static int bounded;
static int with_flag;
static int sleeping;
static int pair;
static int stop;

static void* owner(void* arg)
{
  pthread_mutex_lock(&inner);
  data = 1;
  if (with_flag) { // Keeps the mutex
    pthread_mutex_lock(&outer);
    stop = 1;
    pthread_mutex_unlock(&outer);
    return NULL;
  }
  pthread_mutex_unlock(&inner);
  return NULL;
}

static void* sleeping_spinner(void* arg)
{
  while (pthread_mutex_trylock(&inner) != 0)
    usleep(1000);
  data++;
  pthread_mutex_unlock(&inner);
  return NULL;
}

static void* spinner(void* arg)
{
  while (!bounded || attempts < 3) {
    if (bounded)
      attempts++;
    pthread_mutex_lock(&outer);
    if (stop) {
      pthread_mutex_unlock(&outer);
      return NULL;
    }
    if (pthread_mutex_trylock(&inner) == 0) {
      int seen = data;
      pthread_mutex_unlock(&inner);
      pthread_mutex_unlock(&outer);
      return (void*)(long)seen;
    }
    pthread_mutex_unlock(&outer);
    if (sleeping)
      usleep(1000);
  }
  return NULL;
}

int main(int argc, char* argv[])
{
  bounded   = argc > 1 && strcmp(argv[1], "bounded") == 0;
  with_flag = argc > 1 && strcmp(argv[1], "flag") == 0;
  sleeping  = argc > 1 && strcmp(argv[1], "sleep") == 0;
  pair      = argc > 1 && strcmp(argv[1], "pair") == 0;
  pthread_t t1;
  pthread_t t2;
  pthread_t t3;
  pthread_create(&t1, NULL, owner, NULL);
  pthread_create(&t2, NULL, pair ? sleeping_spinner : spinner, NULL);
  if (pair)
    pthread_create(&t3, NULL, sleeping_spinner, NULL);
  pthread_join(t1, NULL);
  pthread_join(t2, NULL);
  if (pair)
    pthread_join(t3, NULL);
  return 0;
}
