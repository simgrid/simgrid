/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* What the race detector answers to the tests of data-race-test.
 *
 * The tests give their expected races with ANNOTATE_EXPECT_RACE, printed here so that data-race-test.py knows the
 * expected outcome. Many expectations are only given to ThreadSanitizer, depending on its mode: the queries of the
 * tests are answered as by ThreadSanitizer in pure happens-before mode, which is what the model checker is.
 *
 * This file does not include dynamic_annotations.h, as its declarations would make these definitions weak, like the
 * empty ones of upstream/dynamic_annotations.c that they replace. */

#include <stdio.h>
#include <string.h>

// Called by the tests
const char* ThreadSanitizerQuery(const char* query);
void AnnotateExpectRace(const char* file, int line, const volatile void* mem, const char* description);

const char* ThreadSanitizerQuery(const char* query)
{
  if (strcmp(query, "pure_happens_before") == 0)
    return "1";
  if (strcmp(query, "race_verifier") == 0)
    return "0";
  return ""; // The tests only check that the answer is not NULL
}

void AnnotateExpectRace(const char* file, int line, const volatile void* mem, const char* description)
{
  (void)file;
  (void)line;
  (void)mem;
  fprintf(stderr, "Expected race: %s\n", description);
}
