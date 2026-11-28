#include "host/Test.hpp"
#include "Log.hpp"

void testSeverityFiltering() {
  Serial.clear();
  Log log;
  log.error("hidden by default");
  CHECK(Serial.output.empty());
  log.setLevel(WARNING);
  log.debug("hidden debug");
  log.info("hidden info");
  log.warn("warning %d", 7);
  log.error("failure %s", "details");
  CHECK(Serial.output == "[WARNING] warning 7\n[ERROR] failure details\n");
  log.setLevel(NONE);
  log.error("hidden again");
  CHECK(Serial.output == "[WARNING] warning 7\n[ERROR] failure details\n");
}

void testLiteralStringsAreNotFormats() {
  Serial.clear();
  Log log;
  log.setLevel(INFO);
  log.info(String("100% ready: %s %d"));
  CHECK(Serial.output == "[INFO] 100% ready: %s %d\r\n");
}

void testSerialOutputRouting() {
  Serial.clear();
  Serial1.clear();
  thePrint = (vprintf_like_t)&printToSerial1;
  Log log;
  log.setLevel(DEBUG);
  log.debug("value %.2f", 1.25);
  CHECK(Serial.output.empty());
  CHECK(Serial1.output == "[DEBUG] value 1.25\n");
  thePrint = (vprintf_like_t)&printToSerial0;
}

void testSerialFormattingIsBounded() {
  Serial.clear();
  Log log;
  log.setLevel(INFO);
  std::string message(1000, 'x');
  log.info("%s", message.c_str());
  CHECK(Serial.output == "[INFO] " + std::string(511, 'x') + "\n");
}

int main() {
  thePrint = (vprintf_like_t)&printToSerial0;
  return runTests({
    {"severity filtering and formatted output", testSeverityFiltering},
    {"literal percent signs", testLiteralStringsAreNotFormats},
    {"serial output routing", testSerialOutputRouting},
    {"bounded serial formatting", testSerialFormattingIsBounded},
  });
}
