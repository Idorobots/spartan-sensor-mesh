#include "host/Test.hpp"
#include "Scheduler.hpp"

struct Fixture {
  Log log;
  Scheduler scheduler;
  Fixture(Timestamp slice = 100): scheduler(slice, log) {
    Clock.reset();
    Serial.clear();
  }
};

void testIdle() {
  Fixture f;
  f.scheduler.begin();
  Clock.advance(42);
  f.scheduler.run();
  CHECK(f.scheduler.now() == 42);
}

void testTimeSlice() {
  Fixture f;
  int calls = 0;
  f.scheduler.spawn(1, [&](Task *) { calls++; Clock.advance(30); });
  f.scheduler.run();
  CHECK(calls == 4);
  CHECK(Clock.time == 120);
  f.scheduler.run();
  CHECK(calls == 8);
}

void testZeroSlice() {
  Fixture f(0);
  int calls = 0;
  f.scheduler.spawn(1, [&](Task *) { calls++; });
  f.scheduler.run();
  CHECK(calls == 1);
}

void testEqualPriorityFairness() {
  Fixture f;
  int first = 0;
  int second = 0;
  f.scheduler.spawn(2, [&](Task *) { first++; Clock.advance(100); });
  f.scheduler.spawn("second", 2, [&](Task *) { second++; Clock.advance(100); });
  for (int i = 0; i < 40; i++) f.scheduler.run();
  CHECK(first == 20);
  CHECK(second == 20);
}

void testWeightedFairness() {
  Fixture f;
  int fast = 0;
  int slow = 0;
  f.scheduler.spawn(1, [&](Task *) { fast++; Clock.advance(100); });
  f.scheduler.spawn(4, [&](Task *) { slow++; Clock.advance(100); });
  for (int i = 0; i < 100; i++) f.scheduler.run();
  CHECK(fast > slow);
  CHECK(std::abs(fast - slow * 4) <= 4);
}

void testSleepDeadline() {
  Fixture f;
  int calls = 0;
  f.scheduler.spawn(1, [&](Task *task) {
    if (++calls == 1) { Clock.advance(5); task->sleep(2); }
    else task->kill();
  });
  f.scheduler.run();
  CHECK(calls == 1); // Sleeping yields before the time slice expires.
  Clock.reset(2004);
  f.scheduler.run();
  CHECK(calls == 1);
  Clock.advance(1);
  f.scheduler.run();
  CHECK(calls == 2); // Millisecond sleep expires exactly at 2005 microseconds.
}

void testWaitingOrder() {
  Fixture f;
  const int delays[] = {30, 10, 20};
  int calls[] = {0, 0, 0};
  std::vector<int> resumed;
  for (int i = 0; i < 3; i++) {
    f.scheduler.spawn(1, [&, i](Task *task) {
      if (++calls[i] == 1) task->sleep(delays[i]);
      else { resumed.push_back(i); task->kill(); }
    });
  }
  for (int i = 0; i < 3; i++) f.scheduler.run();
  for (int i = 1; i <= 3; i++) {
    Clock.reset(i * 10000);
    f.scheduler.run();
    CHECK(resumed.size() == (size_t)i);
  }
  CHECK((resumed == std::vector<int>{1, 2, 0}));
}

void testZeroSleep() {
  Fixture f;
  int calls = 0;
  f.scheduler.spawn(1, [&](Task *task) {
    if (++calls == 1) task->sleep(0);
    else task->kill();
  });
  f.scheduler.run();
  CHECK(calls == 1);
  f.scheduler.run();
  CHECK(calls == 2);
}

void testSleepDoesNotBlockOtherTasks() {
  Fixture f;
  int sleeping = 0;
  int working = 0;
  f.scheduler.spawn(1, [&](Task *task) { sleeping++; task->sleep(100); });
  f.scheduler.spawn(1, [&](Task *) { working++; Clock.advance(100); });
  for (int i = 0; i < 10; i++) f.scheduler.run();
  CHECK(sleeping == 1);
  CHECK(working == 9);
}

void testClockWraparound() {
  Fixture f;
  const uint64_t cycle = 0x100000000ULL;
  Clock.reset(cycle - 1);
  CHECK(f.scheduler.now() == cycle - 1);
  CHECK(f.scheduler.now() == cycle - 1); // Equal timestamps are not wraps.
  Clock.advance(1);
  CHECK(f.scheduler.now() == cycle);
  Clock.reset(2 * cycle - 1);
  CHECK(f.scheduler.now() == 2 * cycle - 1);
  Clock.advance(2);
  CHECK(f.scheduler.now() == 2 * cycle + 1);
}

void testSleepAcrossWraparound() {
  Fixture f;
  Clock.reset(0x100000000ULL - 500);
  int calls = 0;
  f.scheduler.spawn(1, [&](Task *task) {
    if (++calls == 1) task->sleep(1);
    else task->kill();
  });
  f.scheduler.run();
  Clock.advance(999);
  f.scheduler.run();
  CHECK(calls == 1);
  Clock.advance(1);
  f.scheduler.run();
  CHECK(calls == 2);
}

void testTimeSliceAcrossWraparound() {
  Fixture f;
  Clock.reset(0x100000000ULL - 50);
  int calls = 0;
  f.scheduler.spawn(1, [&](Task *) { calls++; Clock.advance(30); });
  f.scheduler.run();
  CHECK(calls == 4);
  CHECK(f.scheduler.now() == 0x100000000ULL + 70);
}

void testEqualDeadlinesWakeAllTasks() {
  Fixture f;
  int calls[] = {0, 0, 0};
  for (int i = 0; i < 3; i++) {
    f.scheduler.spawn(1, [&, i](Task *task) {
      if (++calls[i] == 1) task->sleep(1);
      else task->kill();
    });
  }
  for (int i = 0; i < 3; i++) f.scheduler.run();
  Clock.advance(1000);
  for (int i = 0; i < 3; i++) f.scheduler.run();
  for (int count : calls) CHECK(count == 2);
}

void testSelfKillReleasesCallback() {
  Fixture f;
  int calls = 0;
  auto owner = std::make_shared<int>(7);
  std::weak_ptr<int> lifetime = owner;
  f.scheduler.spawn(1, [&, owner](Task *task) { calls++; task->kill(); });
  owner.reset();
  CHECK(!lifetime.expired());
  f.scheduler.run();
  CHECK(calls == 1);
  CHECK(lifetime.expired());
  f.scheduler.run();
  CHECK(calls == 1);
}

void testCancelBeforeFirstRun() {
  Fixture f;
  int calls = 0;
  Task *task = f.scheduler.spawn(1, [&](Task *) { calls++; Clock.advance(100); });
  task->kill();
  f.scheduler.run();
  CHECK(calls == 0);
}

void testCancelSleepingTask() {
  Fixture f;
  int calls = 0;
  Task *task = f.scheduler.spawn(1, [&](Task *self) { calls++; self->sleep(1); });
  f.scheduler.run();
  task->kill();
  Clock.advance(1001);
  f.scheduler.run();
  CHECK(calls == 1);
}

void testSpawnDuringCallback() {
  Fixture f;
  int parents = 0;
  int children = 0;
  f.scheduler.spawn(1, [&](Task *task) {
    parents++;
    f.scheduler.spawn(1, [&](Task *child) { children++; child->kill(); });
    task->kill();
  });
  f.scheduler.run();
  f.scheduler.run();
  CHECK(parents == 1);
  CHECK(children == 1);
}

void testSpawnThenSleep() {
  Fixture f;
  int parents = 0;
  int children = 0;
  f.scheduler.spawn(1, [&](Task *task) {
    if (++parents == 1) {
      f.scheduler.spawn(1, [&](Task *child) { children++; child->kill(); });
      task->sleep(1);
    } else task->kill();
  });
  f.scheduler.run();
  f.scheduler.run();
  CHECK(parents == 1);
  CHECK(children == 1);
  Clock.advance(1000);
  f.scheduler.run();
  CHECK(parents == 2);
}

void testKillPreservesOtherTasks() {
  Fixture f;
  int first = 0;
  int cancelled = 0;
  int last = 0;
  Task *task = f.scheduler.spawn(1, [&](Task *) { cancelled++; Clock.advance(100); });
  f.scheduler.spawn(1, [&](Task *) { first++; Clock.advance(100); });
  f.scheduler.spawn(1, [&](Task *) { last++; Clock.advance(100); });
  task->kill();
  for (int i = 0; i < 5; i++) f.scheduler.run();
  CHECK(cancelled == 0);
  CHECK(first == 2);
  CHECK(last == 2);
}

void testWakeDoesNotStarveExistingTask() {
  Fixture f;
  int waking = 0;
  int working = 0;
  f.scheduler.spawn(1, [&](Task *task) {
    if (++waking == 1) task->sleep(100);
    else Clock.advance(100);
  });
  f.scheduler.spawn(1, [&](Task *) { working++; Clock.advance(100); });
  while (Clock.time < 100000) f.scheduler.run();
  int beforeWake = working;
  for (int i = 0; i < 4; i++) f.scheduler.run();
  CHECK(working >= beforeWake + 1);
  CHECK(waking >= 2);
}

void testSpawnDoesNotStarveExistingTask() {
  Fixture f;
  int original = 0;
  int newcomer = 0;
  f.scheduler.spawn(1, [&](Task *) { original++; Clock.advance(100); });
  for (int i = 0; i < 100; i++) f.scheduler.run();
  f.scheduler.spawn(1, [&](Task *) { newcomer++; Clock.advance(100); });
  for (int i = 0; i < 4; i++) f.scheduler.run();
  CHECK(original >= 101);
  CHECK(newcomer >= 1);
}

void testDestructorReleasesAllQueues() {
  auto running = std::make_shared<int>(1);
  auto waiting = std::make_shared<int>(2);
  std::weak_ptr<int> runningLifetime = running;
  std::weak_ptr<int> waitingLifetime = waiting;
  {
    Fixture f;
    f.scheduler.spawn(1, [waiting](Task *task) { task->sleep(100); });
    f.scheduler.run();
    f.scheduler.spawn(1, [running](Task *) { Clock.advance(100); });
    running.reset();
    waiting.reset();
    CHECK(!runningLifetime.expired());
    CHECK(!waitingLifetime.expired());
  }
  CHECK(runningLifetime.expired());
  CHECK(waitingLifetime.expired());
}

void testMonitorWithoutElapsedTime() {
  Fixture f;
  f.log.setLevel(DEBUG);
  f.scheduler.spawn("worker", 1, [](Task *) { Clock.advance(100); });
  f.scheduler.monitor();
  f.scheduler.monitor();
  CHECK(Serial.output.empty());
  f.scheduler.run();
  f.scheduler.monitor();
  CHECK(Serial.output.find("worker") != std::string::npos);
  Serial.clear();
  f.scheduler.monitor();
  CHECK(Serial.output.empty());
}

int main() {
  // Exercise the real logger used by Scheduler::monitor().
  thePrint = (vprintf_like_t)&printToSerial0;
  return runTests({
    {"idle scheduler", testIdle},
    {"cooperative time slice", testTimeSlice},
    {"zero time slice", testZeroSlice},
    {"equal priority fairness", testEqualPriorityFairness},
    {"weighted fairness", testWeightedFairness},
    {"exact sleep deadline", testSleepDeadline},
    {"ordered wakeups", testWaitingOrder},
    {"zero sleep yields", testZeroSleep},
    {"sleeping does not block", testSleepDoesNotBlockOtherTasks},
    {"32-bit clock wraparound", testClockWraparound},
    {"sleep across wraparound", testSleepAcrossWraparound},
    {"time slice across wraparound", testTimeSliceAcrossWraparound},
    {"equal deadlines wake all tasks", testEqualDeadlinesWakeAllTasks},
    {"self kill releases callback", testSelfKillReleasesCallback},
    {"cancel before first run", testCancelBeforeFirstRun},
    {"cancel sleeping task", testCancelSleepingTask},
    {"spawn during callback", testSpawnDuringCallback},
    {"spawn then sleep", testSpawnThenSleep},
    {"cancellation preserves other tasks", testKillPreservesOtherTasks},
    {"waking tasks do not starve existing tasks", testWakeDoesNotStarveExistingTask},
    {"new tasks do not starve existing tasks", testSpawnDoesNotStarveExistingTask},
    {"destructor releases both queues", testDestructorReleasesAllQueues},
    {"monitor at unchanged timestamp", testMonitorWithoutElapsedTime},
  });
}
