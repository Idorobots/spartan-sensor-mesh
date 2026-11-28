#include "host/Test.hpp"
#include "Device.hpp"

class StringOutput: public Print {
public:
  std::string body;
  size_t write(uint8_t value) override {
    body += (char)value;
    return 1;
  }
};

class TestReading: public Reading<float> {
public:
  TestReading(String name, String model, String type, String unit, float last):
    Reading<float>(name, model, type, new Value<float>(unit, -1e30f, 1e30f)) {
    sValue->add(last);
  }
  void counters(uint32_t errors, uint32_t measurements) {
    nErrors = errors;
    nMeasurements = measurements;
  }
};

std::string render(const Device &device) {
  StringOutput output;
  device.writeMetrics(output);
  return output.body;
}

size_t occurrences(const std::string &body, const std::string &text) {
  size_t count = 0;
  size_t pos = 0;
  while ((pos = body.find(text, pos)) != std::string::npos) {
    count++;
    pos += text.length();
  }
  return count;
}

void testEmpty() {
  Device device("desktop", "PiWM", "Scala Agent", "password");
  CHECK(render(device).empty());
}

void testValuesAndCounters() {
  Device device("desktop", "PiWM", "Scala Agent", "password");
  TestReading reading("UPS Battery", "nut", "battery.charge", "%", 87);
  reading.counters(2, 4294967295U);
  reading.setStatus("ok");
  device.attach(&reading);
  const std::string labels = "{group=\"PiWM\",model=\"desktop\",name=\"Scala Agent\",reading_name=\"UPS Battery\",status=\"ok\"}";
  CHECK(render(device) ==
    "# HELP ssm_nut_battery_charge Current value of the \"UPS Battery\" reading.\n"
    "# TYPE ssm_nut_battery_charge gauge\n"
    "ssm_nut_battery_charge" + labels + " 87\n"
    "# HELP ssm_nut_battery_charge_errors_total Total number of errors for the \"UPS Battery\" reading.\n"
    "# TYPE ssm_nut_battery_charge_errors_total counter\n"
    "ssm_nut_battery_charge_errors_total" + labels + " 2\n"
    "# HELP ssm_nut_battery_charge_measurements_total Total number of measurements for the \"UPS Battery\" reading.\n"
    "# TYPE ssm_nut_battery_charge_measurements_total counter\n"
    "ssm_nut_battery_charge_measurements_total" + labels + " 4294967295\n");
}

void testGroupingAndUnits() {
  Device device("desktop", "PiWM", "Scala Agent", "password");
  TestReading usd("USD", "Currency-Feed", "PLN", "PLN", 3.75);
  TestReading eur("EUR", "currency feed", "PLN", "PLN", 4.25);
  TestReading other("Other", "sensor", "Temperature", "\xC2\xB0" "C", -0.125);
  TestReading unitless("Unitless", "sensor", "Ratio", "", 0);
  device.attach(&usd);
  device.attach(&other);
  device.attach(&eur);
  device.attach(&unitless);
  std::string body = render(device);
  CHECK(occurrences(body, "# HELP ssm_currency_feed_pln_pln ") == 1);
  CHECK(occurrences(body, "# TYPE ssm_currency_feed_pln_pln gauge\n") == 1);
  CHECK(occurrences(body, "# TYPE ssm_currency_feed_pln_errors_total counter\n") == 1);
  CHECK(occurrences(body, "# TYPE ssm_currency_feed_pln_measurements_total counter\n") == 1);
  size_t family = body.find("# TYPE ssm_currency_feed_pln_pln gauge\n");
  size_t next = body.find("# HELP", family);
  std::string samples = body.substr(family, next - family);
  CHECK(samples.find("reading_name=\"USD\",status=\"init\"} 3.75\n") != std::string::npos);
  CHECK(samples.find("reading_name=\"EUR\",status=\"init\"} 4.25\n") != std::string::npos);
  CHECK(body.find("# TYPE ssm_sensor_temperature_c gauge\n") != std::string::npos);
  CHECK(body.find("reading_name=\"Other\",status=\"init\"} -0.125\n") != std::string::npos);
  CHECK(body.find("# TYPE ssm_sensor_ratio gauge\n") != std::string::npos);
}

void testEscapingAndPrecision() {
  Device device("model\\path", "group\nline", "device\"name", "password");
  TestReading reading("probe\"\\\nline", "__A--B__", "X.Y", "V", 0.000012345678f);
  reading.setStatus("error");
  device.attach(&reading);
  std::string body = render(device);
  CHECK(body.find("# HELP ssm__a_b__x_y_v Current value of the \"probe\"\\\\\\nline\" reading.\n") != std::string::npos);
  CHECK(body.find("{group=\"group\\nline\",model=\"model\\\\path\",name=\"device\\\"name\",reading_name=\"probe\\\"\\\\\\nline\",status=\"error\"}") != std::string::npos);
  size_t sample = body.find("\nssm__a_b__x_y_v{");
  size_t number = body.find("} ", sample) + 2;
  CHECK(std::stof(body.substr(number)) == reading.value()->last());
  CHECK(body.back() == '\n');
}

void testNonFiniteValues() {
  Device device("desktop", "group", "device", "password");
  TestReading nan("nan", "test", "nan", "", std::numeric_limits<float>::quiet_NaN());
  TestReading positive("positive", "test", "positive", "", std::numeric_limits<float>::infinity());
  TestReading negative("negative", "test", "negative", "", -std::numeric_limits<float>::infinity());
  device.attach(&nan);
  device.attach(&positive);
  device.attach(&negative);
  std::string body = render(device);
  CHECK(body.find("} NaN\n") != std::string::npos);
  CHECK(body.find("} +Inf\n") != std::string::npos);
  CHECK(body.find("} -Inf\n") != std::string::npos);
}

int main() {
  return runTests({
    {"empty metrics", testEmpty},
    {"metric values and counters", testValuesAndCounters},
    {"metric grouping and units", testGroupingAndUnits},
    {"metric escaping and precision", testEscapingAndPrecision},
    {"non-finite metric values", testNonFiniteValues},
  });
}
