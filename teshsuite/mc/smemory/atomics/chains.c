/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Correct program with chains of atomics, some of them racing, some ordered by other synchronizations, to pin the
 * numbers of states and traces that ODPOR explores. The scenario is given on the command line:
 *  - chains: two threads make chains of atomics on their own counter, around one increment of a shared counter.
 *  - mutex:  two threads increment a shared counter twice inside a critical section, then their own counter.
 *  - join:   a thread updates a counter between its creation and its join by main, which updates it before and after.
 *  - split:  three threads; the first one stores to a shared variable in the middle of a chain of atomics on its own
 *            counter, the two others store to it once, so that the reversals start inside the chain of the first.
 *  - sleep:  the second thread stores to a shared variable, which the first one loads then stores within a chain on
 *            its own counter: once the store of the second thread is asleep, the load of the first wakes it up in the
 *            middle of the chain, without being in a race with it (the store of the first lies in between).
 *  - multi:  the first thread makes a long chain touching three shared variables at different places, the second
 *            stores to two of them and the third to the last one: several reversals start inside the same chain.
 *  - counter: three threads increment a shared counter twice (or as many times as the second argument says) with a
 *            load then a store, inside chains on their own counter: thousands of traces, with deep subtrees below the
 *            places where the reversals start.
 *  - mixed:  two threads increment a shared counter inside a critical section, then make a chain on their own counter
 *            around another increment of the shared counter, outside of the critical section. */

#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

atomic_int own[3];
atomic_int shared;
atomic_int others[3];
pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
const char* scenario;
int increments = 2;

static void* worker(void* arg)
{
  long id = (long)arg;
  if (strcmp(scenario, "chains") == 0) {
    atomic_fetch_add(&own[id], 1);
    atomic_fetch_add(&own[id], 1);
    atomic_fetch_add(&shared, 1);
    atomic_fetch_add(&own[id], 1);
    atomic_fetch_add(&own[id], 1);
  } else if (strcmp(scenario, "mutex") == 0) {
    pthread_mutex_lock(&mutex);
    atomic_fetch_add(&shared, 1);
    atomic_fetch_add(&shared, 1);
    pthread_mutex_unlock(&mutex);
    atomic_fetch_add(&own[id], 1);
    atomic_fetch_add(&own[id], 1);
  } else if (strcmp(scenario, "join") == 0) {
    atomic_fetch_add(&shared, 1);
    atomic_fetch_add(&shared, 1);
  } else if (strcmp(scenario, "split") == 0) {
    if (id == 0) {
      atomic_fetch_add(&own[0], 1);
      atomic_fetch_add(&own[0], 1);
      atomic_store(&shared, 1);
      atomic_fetch_add(&own[0], 1);
    } else {
      atomic_store(&shared, 2);
    }
  } else if (strcmp(scenario, "sleep") == 0) {
    if (id == 0) {
      atomic_fetch_add(&own[0], 1);
      (void)atomic_load(&shared);
      atomic_fetch_add(&own[0], 1);
      atomic_store(&shared, 1);
    } else {
      atomic_store(&shared, 2);
    }
  } else if (strcmp(scenario, "multi") == 0) {
    if (id == 0) {
      atomic_fetch_add(&own[0], 1);
      atomic_store(&others[0], 1);
      atomic_fetch_add(&own[0], 1);
      atomic_fetch_add(&own[0], 1);
      atomic_store(&others[1], 1);
      atomic_fetch_add(&own[0], 1);
      atomic_store(&others[2], 1);
      atomic_fetch_add(&own[0], 1);
    } else if (id == 1) {
      atomic_store(&others[0], 2);
      atomic_store(&others[1], 2);
    } else {
      atomic_store(&others[2], 2);
    }
  } else if (strcmp(scenario, "counter") == 0) {
    for (int i = 0; i < increments; i++) {
      atomic_fetch_add(&own[id], 1);
      int value = atomic_load(&shared);
      atomic_fetch_add(&own[id], 1);
      atomic_store(&shared, value + 1);
    }
    atomic_fetch_add(&own[id], 1);
  } else { // mixed
    pthread_mutex_lock(&mutex);
    atomic_fetch_add(&shared, 1);
    pthread_mutex_unlock(&mutex);
    atomic_fetch_add(&own[id], 1);
    atomic_fetch_add(&shared, 1);
    atomic_fetch_add(&own[id], 1);
  }
  return NULL;
}

int main(int argc, char* argv[])
{
  if (argc < 2) {
    fprintf(stderr, "Usage: %s chains|mutex|join|split|sleep|multi|counter [increments]|mixed\n", argv[0]);
    return 1;
  }
  scenario  = argv[1];
  if (argc > 2)
    increments = atoi(argv[2]);
  int count = 2;
  if (strcmp(scenario, "split") == 0 || strcmp(scenario, "multi") == 0 || strcmp(scenario, "counter") == 0)
    count = 3;
  pthread_t threads[3];
  if (strcmp(scenario, "join") == 0) {
    atomic_store(&shared, 1);
    pthread_create(&threads[0], NULL, worker, (void*)0);
    pthread_join(threads[0], NULL);
    atomic_fetch_add(&shared, 1);
    return 0;
  }
  for (long i = 0; i < count; i++)
    pthread_create(&threads[i], NULL, worker, (void*)i);
  for (long i = 0; i < count; i++)
    pthread_join(threads[i], NULL);
  return 0;
}
