/* Copyright (c) 2026. The SimGrid Team. All rights reserved.          */

/* This program is free software; you can redistribute it and/or modify it
 * under the terms of the license (GNU LGPL) which comes with this package. */

/* A replacement of the small part of googletest used by the tests of data-race-test, which is not googletest: tests
 * are registered by name in a map, and run one at a time by main.cpp, so that each test is a separate exploration of
 * the model checker. A failed expectation aborts the program, which the model checker reports as a crash.
 *
 * The upstream files include it as <gtest/gtest.h>, a header that CMakeLists.txt generates in the build tree. */

#ifndef DATA_RACE_TEST_TESTING_MOCK_H
#define DATA_RACE_TEST_TESTING_MOCK_H

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <sstream>
#include <string>

namespace testing {

class Test {
public:
  virtual ~Test() = default;
  virtual void SetUp() {}
  virtual void TearDown() {}
  virtual void TestBody() = 0;
};

namespace internal {
using Factory = std::unique_ptr<Test> (*)();
std::map<std::string, Factory>& registry(); // Test name ("Case.Name") -> test factory, defined in main.cpp
inline int GetTestTypeId()
{
  return 0;
}
struct Registrar {
  Registrar(const char* name, Factory factory) { registry()[name] = factory; }
};
// Aborts with the message streamed into it, for FAIL() << ...
struct Failure {
  std::ostringstream message;
  Failure(const char* file, int line) { message << file << ":" << line << ": "; }
  template <class T> Failure& operator<<(const T& value)
  {
    message << value;
    return *this;
  }
  [[noreturn]] ~Failure()
  {
    fprintf(stderr, "%s\n", message.str().c_str());
    abort();
  }
};
} // namespace internal
} // namespace testing

#define GTEST_TEST_(case_name, test_name, parent, type_id)                                                             \
  class case_name##_##test_name##_Test : public parent {                                                               \
    void TestBody() override;                                                                                          \
  };                                                                                                                   \
  static ::testing::internal::Registrar case_name##_##test_name##_registrar(                                           \
      #case_name "." #test_name,                                                                                       \
      []() -> std::unique_ptr<::testing::Test> { return std::make_unique<case_name##_##test_name##_Test>(); });        \
  void case_name##_##test_name##_Test::TestBody()

#define TEST(case_name, test_name) GTEST_TEST_(case_name, test_name, ::testing::Test, 0)

#define FAIL() ::testing::internal::Failure(__FILE__, __LINE__)
#define DATA_RACE_TEST_CHECK(condition)                                                                                \
  do {                                                                                                                 \
    if (not(condition))                                                                                                \
      FAIL() << "Failed: " #condition;                                                                                 \
  } while (0)
#define EXPECT_TRUE(condition) DATA_RACE_TEST_CHECK(condition)
#define EXPECT_EQ(expected, actual) DATA_RACE_TEST_CHECK((expected) == (actual))
#define EXPECT_LT(a, b) DATA_RACE_TEST_CHECK((a) < (b))
#define EXPECT_STREQ(expected, actual) DATA_RACE_TEST_CHECK(strcmp((expected), (actual)) == 0)
#define ASSERT_TRUE(condition) EXPECT_TRUE(condition)
#define ASSERT_STREQ(expected, actual) EXPECT_STREQ(expected, actual)
// Death tests need a fork, which the model checker does not support in the verified program: skip the statement
#define ASSERT_DEBUG_DEATH(statement, regex) (void)0

#endif
