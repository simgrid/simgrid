/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Correct program: two threads share an object through a std::shared_ptr, and the last one to drop its copy deletes
 * the object. This is how the states of the parallel explorer of SimGrid are shared between its threads.
 *
 * The reference count of std::shared_ptr is updated by atomics inlined from the headers of libstdc++, so they are
 * instrumented. No race must be reported between the reads of the object and its deletion. This needs sthread to tell
 * the glibc that the program is no longer single-threaded: libstdc++ updates the counts without atomics otherwise. */

#include <memory>
#include <pthread.h>

struct Object {
  int data = 42;
};

static void* user(void* arg)
{
  auto* copy = static_cast<std::shared_ptr<Object>*>(arg);
  int data   = (*copy)->data;
  delete copy;
  return reinterpret_cast<void*>(static_cast<long>(data));
}

int main()
{
  auto object = std::make_shared<Object>();
  pthread_t t1;
  pthread_t t2;
  pthread_create(&t1, nullptr, user, new std::shared_ptr<Object>(object));
  pthread_create(&t2, nullptr, user, new std::shared_ptr<Object>(object));
  object.reset();
  pthread_join(t1, nullptr);
  pthread_join(t2, nullptr);
  return 0;
}
