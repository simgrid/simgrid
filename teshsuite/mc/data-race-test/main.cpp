/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* Runs one test of data-race-test, given by its name: "testN" for the tests registered with REGISTER_TEST, and
 * "Case.Name" for the ones written with TEST. This replaces old_test_suite.cc, whose main() needs googletest. */

#include "old_test_suite.h"

#include "testing_mock.h"

#include <cstdio>
#include <cstring>
#include <string>

// Declared by old_test_suite.h
Mutex printf_mu;
std::map<int, Test>* TheMapOfTests = nullptr;

std::map<std::string, testing::internal::Factory>& testing::internal::registry()
{
  static std::map<std::string, Factory> tests;
  return tests;
}

int main(int argc, char* argv[])
{
  if (argc != 2) {
    fprintf(stderr, "Usage: %s test_name\n", argv[0]);
    return 1;
  }
  int id;
  int length;
  if (sscanf(argv[1], "test%d%n", &id, &length) == 1 && argv[1][length] == '\0' && TheMapOfTests->contains(id)) {
    (*TheMapOfTests)[id].Run();
    ANNOTATE_FLUSH_EXPECTED_RACES();
    return 0;
  }
  auto const& registry = testing::internal::registry();
  if (auto it = registry.find(argv[1]); it != registry.end()) {
    auto test = it->second();
    test->SetUp();
    test->TestBody();
    test->TearDown();
    return 0;
  }
  fprintf(stderr, "Unknown test: %s\n", argv[1]);
  return 1;
}
