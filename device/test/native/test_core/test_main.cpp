#include "host/Test.hpp"
#include "Device.hpp"

void testOnlineStatistics() {
  Value<float> value("V", -100, 100);
  CHECK(value.samples() == 0);
  CHECK(value.mean() == 0);
  CHECK(value.variance() == 0);
  value.add(2);
  CHECK(value.last() == 2);
  CHECK(value.mean() == 2);
  CHECK(value.variance() == 0);
  for (float sample : {4, 4, 4, 5, 5, 7, 9}) value.add(sample);
  CHECK(value.samples() == 8);
  CHECK(value.last() == 9);
  CHECK(near(value.mean(), 5));
  CHECK(near(value.variance(), 32.0 / 7)); // Sample variance, not population variance.
}

void testStableStatistics() {
  Value<double> value("", -1e12, 1e12);
  for (double sample : {1e9 + 1, 1e9 + 2, 1e9 + 3}) value.add(sample);
  CHECK(near(value.mean(), 1e9 + 2));
  CHECK(near(value.variance(), 1));
}

void testMinMax() {
  MinMaxValue<float> negative("", -100, 100);
  negative.add(-5);
  negative.add(-3);
  negative.add(-8);
  CHECK(negative.minimum() == -8);
  CHECK(negative.maximum() == -3);
  MinMaxValue<float> positive("", -100, 100);
  positive.add(5);
  positive.add(3);
  CHECK(positive.minimum() == 3);
  CHECK(positive.maximum() == 5);
}

void testWindowWarmupAndEviction() {
  WindowedValue<float> value(3, "V", -100, 100);
  CHECK(value.samples() == 0);
  CHECK(value.variance() == 0);
  value.add(2);
  CHECK(value.samples() == 1);
  CHECK(value.mean() == 2); // Unfilled slots must not dilute the mean.
  CHECK(value.variance() == 0);
  value.add(4);
  CHECK(value.samples() == 2);
  CHECK(value.mean() == 3);
  CHECK(value.variance() == 1); // Windowed variance is population variance.
  value.add(6);
  value.add(8); // Current window: 4, 6, 8.
  CHECK(value.samples() == 3);
  CHECK(value.last() == 8);
  CHECK(value.mean() == 6);
  CHECK(near(value.variance(), 8.0 / 3));
  value.add(10);
  value.add(12);
  value.add(14); // More than one full revolution: 10, 12, 14.
  CHECK(value.samples() == 3);
  CHECK(value.mean() == 12);
  CHECK(near(value.variance(), 8.0 / 3));
}

void testSingleElementWindow() {
  WindowedValue<float> value(1, "", -100, 100);
  for (float sample : {7, -2, 15}) {
    value.add(sample);
    CHECK(value.samples() == 1);
    CHECK(value.last() == sample);
    CHECK(value.mean() == sample);
    CHECK(value.variance() == 0);
  }
}

void testLongRunningWindow() {
  WindowedValue<float> value(3, "", -100000, 100000);
  for (int i = 0; i < 70000; i++) value.add(i);
  CHECK(value.samples() == 3);
  CHECK(value.last() == 69999);
  CHECK(value.mean() == 69998);
  CHECK(near(value.variance(), 2.0 / 3));
}

void testReadingValidationAndRecovery() {
  Reading<float> reading("voltage", "test", "voltage", new Value<float>("V", -10, 10));
  CHECK(reading.status() == "init");
  CHECK(reading.errors() == 0);
  CHECK(reading.measurements() == 0);
  reading.add(-10);
  reading.add(10); // Both range endpoints are valid.
  CHECK(reading.status() == "ok");
  CHECK(reading.measurements() == 2);
  CHECK(reading.value()->mean() == 0);
  for (float invalid : {-11.0f, 11.0f, std::numeric_limits<float>::quiet_NaN(),
                        std::numeric_limits<float>::infinity(),
                        -std::numeric_limits<float>::infinity()}) {
    reading.add(invalid);
    CHECK(reading.status() == "error");
    CHECK(reading.value()->last() == 10);
    CHECK(reading.value()->samples() == 2);
    CHECK(reading.measurements() == 2);
  }
  CHECK(reading.errors() == 5);
  CHECK(!reading.lastError().empty());
  reading.add(3);
  CHECK(reading.status() == "ok");
  CHECK(reading.errors() == 5); // Recovery does not reset cumulative counters.
  CHECK(reading.measurements() == 3);
  CHECK(reading.value()->last() == 3);
}

void testReadingErrorHistory() {
  Reading<float> reading("r", "model", "type", new Value<float>("", 0, 10));
  reading.setError("first failure");
  reading.setError("second failure");
  CHECK(reading.errors() == 2);
  CHECK(reading.lastError() == "second failure");
  reading.add(4);
  CHECK(reading.lastError() == "second failure");
  CHECK(reading.model() == "model");
  CHECK(reading.type() == "type");
  CHECK(reading.name() == "r");
}

struct TrackedValue: public Value<float> {
  int &destructions;
  TrackedValue(int &counter): Value<float>("", 0, 10), destructions(counter) {}
  ~TrackedValue() override { destructions++; }
};

void testReadingOwnsValue() {
  int destructions = 0;
  {
    Reading<float> reading("r", "m", "t", new TrackedValue(destructions));
    CHECK(destructions == 0);
  }
  CHECK(destructions == 1);
}

void testDeviceDefaults() {
  Device defaultDevice;
  CHECK(defaultDevice.name() == "SSM-aabbccdd");
  CHECK(defaultDevice.group() == defaultDevice.name());
  CHECK(defaultDevice.password() == "");
  Device generated("esp", "password");
  CHECK(generated.model() == "esp");
  CHECK(generated.name() == defaultDevice.name());
  CHECK(generated.password() == "password");
  Device named("esp", "office", "password");
  CHECK(named.name() == "office");
  CHECK(named.group() == "office");
  Device grouped("esp", "upstairs", "office", "password");
  CHECK(grouped.name() == "office");
  CHECK(grouped.group() == "upstairs");
}

void testDeviceDoesNotOwnReadings() {
  int destructions = 0;
  Reading<float> reading("r", "m", "t", new TrackedValue(destructions));
  {
    Device device;
    device.attach(&reading);
  }
  CHECK(destructions == 0);
  reading.add(5);
  CHECK(reading.value()->last() == 5);
}

void testListTraversalAndMembership() {
  int calls = 0;
  foreach<int>(nullptr, [&](int) { calls++; });
  CHECK(calls == 0);
  CHECK(!contains<int>(nullptr, 5));
  List<int> list(3, new List<int>(1, new List<int>(3, nullptr)));
  std::vector<int> seen;
  foreach<int>(&list, [&](int item) { seen.push_back(item); });
  CHECK((seen == std::vector<int>{3, 1, 3}));
  CHECK(contains(&list, 3));
  CHECK(contains(&list, 1));
  CHECK(!contains(&list, 2));
}

void testListDestroysTail() {
  auto owner = std::make_shared<int>(1);
  std::weak_ptr<int> lifetime = owner;
  {
    List<std::shared_ptr<int>> list(nullptr, new List<std::shared_ptr<int>>(owner, nullptr));
    owner.reset();
    CHECK(!lifetime.expired());
  }
  CHECK(lifetime.expired());
}

int main() {
  return runTests({
    {"online mean and sample variance", testOnlineStatistics},
    {"numerically stable statistics", testStableStatistics},
    {"positive and negative extrema", testMinMax},
    {"window warmup and repeated eviction", testWindowWarmupAndEviction},
    {"single-element window", testSingleElementWindow},
    {"long-running window", testLongRunningWindow},
    {"reading validation and recovery", testReadingValidationAndRecovery},
    {"reading error history", testReadingErrorHistory},
    {"reading owns its value", testReadingOwnsValue},
    {"device identity defaults", testDeviceDefaults},
    {"device does not own attached readings", testDeviceDoesNotOwnReadings},
    {"list traversal and membership", testListTraversalAndMembership},
    {"list destroys its tail", testListDestroysTail},
  });
}
