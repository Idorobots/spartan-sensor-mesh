#ifndef SSM_TEST_ARDUINO_JSON_H
#define SSM_TEST_ARDUINO_JSON_H

#include "Arduino.h"

// JSON serialization is outside the metrics renderer; satisfy the existing
// Device/Reading serialization methods without introducing a JSON dependency.
class JSONVar {
public:
  JSONVar &operator[](const char *) { return *this; }
  JSONVar &operator[](unsigned int) { return *this; }
  template<typename T> JSONVar &operator=(const T &) { return *this; }
};

struct TestJSON {
  String stringify(const JSONVar &) const { return ""; }
};

extern JSONVar undefined;
extern TestJSON JSON;

#endif
