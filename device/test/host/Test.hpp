#ifndef SSM_HOST_TEST_HPP
#define SSM_HOST_TEST_HPP

#include <cmath>
#include <functional>
#include <initializer_list>
#include <iostream>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>
#include <unity.h>

#define CHECK(condition) do { \
  if (!(condition)) throw std::runtime_error( \
    std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #condition); \
} while (false)

inline bool near(double actual, double expected, double tolerance = 0.00001) {
  return std::fabs(actual - expected) <= tolerance;
}

using TestCase = std::pair<const char *, std::function<void()>>;

namespace host_test {
static const TestCase *current;
static std::string failureMessage;

inline void invoke() {
  failureMessage.clear();
  try {
    current->second();
  } catch (const std::exception &failure) {
    failureMessage = failure.what();
  }
  // CHECK throws so C++ fixtures unwind normally. Report to Unity only after
  // leaving the catch: Unity uses longjmp, which skips C++ destructors.
  if (!failureMessage.empty()) {
    UnityFail(failureMessage.c_str(), __LINE__);
  }
}
}

inline int runTests(std::initializer_list<TestCase> tests) {
  UNITY_BEGIN();
  for (const auto &test : tests) {
    host_test::current = &test;
    // PlatformIO's Unity parser requires whitespace-free test names.
    std::string name = test.first;
    for (char &c : name) if (c == ' ') c = '_';
    UnityDefaultTestRun(host_test::invoke, name.c_str(), __LINE__);
  }
  return UNITY_END();
}

#endif
