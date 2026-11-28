#ifndef SSM_TEST_ARDUINO_JSON_H
#define SSM_TEST_ARDUINO_JSON_H

#include "Arduino.h"

// Compilation-only JSON adapter. Tests do not exercise JSON configuration or
// serialization: those require the real Arduino_JSON library.
class JSONVar {
public:
  JSONVar &operator[](const char *) { return *this; }
  JSONVar &operator[](unsigned int) { return *this; }
  template<typename T> JSONVar &operator=(const T &) { return *this; }
  bool hasOwnProperty(const char *) const { return false; }
  explicit operator const char *() const { return ""; }
  explicit operator unsigned long() const { return 0; }
  explicit operator int() const { return 0; }
};

struct TestJSON {
  String stringify(const JSONVar &) const { return ""; }
};

extern JSONVar undefined;
extern TestJSON JSON;

#endif
