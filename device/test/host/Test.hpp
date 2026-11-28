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

#define CHECK(condition) do { \
  if (!(condition)) throw std::runtime_error( \
    std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #condition); \
} while (false)

inline bool near(double actual, double expected, double tolerance = 0.00001) {
  return std::fabs(actual - expected) <= tolerance;
}

using TestCase = std::pair<const char *, std::function<void()>>;

inline int runTests(std::initializer_list<TestCase> tests) {
  unsigned int failures = 0;
  for (const auto &test : tests) {
    try {
      test.second();
      std::cout << "PASS " << test.first << std::endl;
    } catch (const std::exception &failure) {
      failures++;
      std::cerr << "FAIL " << test.first << ": " << failure.what() << std::endl;
    }
  }
  std::cout << tests.size() - failures << "/" << tests.size() << " checks passed.\n";
  return failures ? 1 : 0;
}

#endif
