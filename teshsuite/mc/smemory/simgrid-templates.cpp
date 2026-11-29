/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* A correctly synchronized program that uses std::string. In C++20, the members of std::string are constexpr, so this
 * program instantiates them with the memory instrumentation, and the dynamic linker binds the calls of the libstdc++ to
 * these instances, also when SimGrid uses strings on behalf of an actor (e.g. to show the backtrace of each transition
 * in a replay). These accesses are not the program's: they must not race. */

#include <pthread.h>
#include <string>

static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static std::string text;

static void* worker(void* arg)
{
  std::string local(static_cast<const char*>(arg));
  local.append(" and some text that does not fit in the internal buffer of std::string");
  local.replace(0, 3, "abc");
  pthread_mutex_lock(&mutex);
  text += local.substr(2, 20);
  pthread_mutex_unlock(&mutex);
  return nullptr;
}

int main()
{
  pthread_t threads[2];
  pthread_create(&threads[0], nullptr, worker, const_cast<char*>("first thread"));
  pthread_create(&threads[1], nullptr, worker, const_cast<char*>("second thread"));
  for (auto const& thread : threads)
    pthread_join(thread, nullptr);
  return 0;
}
