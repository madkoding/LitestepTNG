// Checks modules/Utilities/ThreadStop.h: a worker that ends in time is joined, a stuck one is
// abandoned after the limit without holding the caller. Built by test_thread_stop.py.
#include "../../modules/Utilities/ThreadStop.h"
#include <atomic>
#include <chrono>
#include <cstdio>

static std::atomic<bool> stop(false);

int main() {
  int failures = 0;

  // A thread that ends in time is joined.
  std::thread quick([] { std::this_thread::sleep_for(std::chrono::milliseconds(50)); });
  bool joined = ThreadStop::JoinOrAbandon(quick, 2000, &stop);
  if (!joined || quick.joinable()) {
    printf("FAIL quick\n");
    ++failures;
  }

  // A stuck thread is abandoned after the limit, and the caller is not held.
  std::thread stuck([] {
    while (!stop.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(20));
    }
  });
  auto start = std::chrono::steady_clock::now();
  bool joinedStuck = ThreadStop::JoinOrAbandon(stuck, 300, &stop);
  long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
    std::chrono::steady_clock::now() - start).count();
  if (joinedStuck || stuck.joinable() || ms < 250 || ms > 1500) {
    printf("FAIL stuck joined=%d ms=%lld\n", joinedStuck, ms);
    ++failures;
  }

  // A thread that was never started.
  std::thread none;
  if (!ThreadStop::JoinOrAbandon(none, 10, &stop)) {
    printf("FAIL none\n");
    ++failures;
  }

  stop = true;
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  printf("abandoned after %lld ms; failures: %d\n", ms, failures);
  return failures;
}
