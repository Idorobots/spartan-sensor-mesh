#ifndef SSM_TEST_ARDUINO_H
#define SSM_TEST_ARDUINO_H

// Minimal host adapters for exercising Device/Reading without ESP hardware.
// Firmware builds validate these interfaces against the real Arduino cores.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <type_traits>

using std::isnan;
using std::isinf;

#define HEX 16

class String: public std::string {
public:
  using std::string::string;
  String(const std::string &value): std::string(value) {}
  template<typename T, typename std::enable_if<std::is_arithmetic<T>::value, int>::type = 0>
  String(T value): std::string(std::to_string(value)) {}
  String(uint32_t, int): std::string("test-chip") {}
  bool startsWith(const char *prefix) const { return compare(0, std::string(prefix).length(), prefix) == 0; }
  bool endsWith(const char *suffix) const {
    size_t n = std::string(suffix).length();
    return length() >= n && compare(length() - n, n, suffix) == 0;
  }
  void remove(size_t index) { erase(index); }
  void remove(size_t index, size_t count) { erase(index, count); }
};

inline String operator+(const String &left, const String &right) {
  return String(static_cast<const std::string &>(left) + static_cast<const std::string &>(right));
}
inline String operator+(const String &left, const char *right) {
  return String(static_cast<const std::string &>(left) + right);
}

class Print {
public:
  virtual ~Print() {}
  virtual size_t write(uint8_t value) = 0;
  size_t print(const char *value) {
    size_t count = 0;
    while (*value) {
      count += write(*value++);
    }
    return count;
  }
  size_t print(const String &value) { return print(value.c_str()); }
  size_t print(unsigned long value) { return print(String(value)); }
};

struct TestESP {
  uint64_t getEfuseMac() const { return 0; }
};
extern TestESP ESP;

#endif
