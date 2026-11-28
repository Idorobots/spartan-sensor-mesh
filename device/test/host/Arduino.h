#ifndef SSM_TEST_ARDUINO_H
#define SSM_TEST_ARDUINO_H

// Minimal host adapters for exercising firmware logic without ESP hardware.
// Firmware builds validate these interfaces against the real Arduino cores.
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <iomanip>
#include <sstream>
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
  template<typename T, typename std::enable_if<std::is_integral<T>::value, int>::type = 0>
  String(T value, int base) {
    std::ostringstream out;
    if (base == HEX) out << std::hex;
    out << value;
    assign(out.str());
  }
  String(double value, int decimals) {
    std::ostringstream out;
    out << std::fixed << std::setprecision(decimals) << value;
    assign(out.str());
  }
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
  uint32_t chipId = 0xaabbccdd;
  uint64_t getEfuseMac() const { return (uint64_t)chipId << 32; }
  uint32_t getChipId() const { return chipId; }
};
extern TestESP ESP;

class TestSerial: public Print {
public:
  uint32_t baudrate = 0;
  std::string output;
  void begin(uint32_t baud) { baudrate = baud; }
  size_t write(uint8_t value) override {
    output += (char)value;
    return 1;
  }
  void clear() { output.clear(); baudrate = 0; }
};
extern TestSerial Serial;
extern TestSerial Serial1;

struct TestClock {
  uint64_t time = 0;
  void reset(uint64_t value = 0) { time = value; }
  void advance(uint64_t microseconds) { time += microseconds; }
};
extern TestClock Clock;

inline uint32_t micros() { return (uint32_t)Clock.time; }

#endif
