#include "src/platform/core_idle_probe.h"

#include <cassert>
#include <cstdio>
#include <initializer_list>
#include <thread>

int main() {
  uint32_t idle = 9, total = 17;
  // Desktop builds have no hardware hook. An unavailable sample is not 0%.
  assert(!CoreIdleProbe::begin());
  assert(!CoreIdleProbe::snapshot(idle, total));
  assert(idle == 9 && total == 17);

  CoreIdleProbe::detail::Ticks counts;
  assert(counts.read(idle, total) && idle == 0 && total == 0);
  for (bool isIdle : {false, true, true, false, true}) counts.record(isIdle);
  assert(counts.read(idle, total) && idle == 3 && total == 5);

  CoreIdleProbe::detail::Ticks wrap{UINT32_MAX - 1u, 1u};
  assert(wrap.read(idle, total) && idle == UINT32_MAX - 1u && total == UINT32_MAX);
  const auto firstIdle = idle, firstTotal = total;
  wrap.record(true);
  wrap.record(false);
  wrap.record(true);
  assert(wrap.read(idle, total));
  assert(idle - firstIdle == 2 && total - firstTotal == 3);

  // Each consistent snapshot of an alternating ISR stream is an exact prefix.
  CoreIdleProbe::detail::Ticks shared;
  std::atomic<bool> done{false};
  std::thread producer([&] {
    for (uint32_t i = 0; i < 200000; ++i) shared.record((i & 1u) == 0);
    done.store(true);
  });
  do {
    if (shared.read(idle, total)) assert(idle == (total + 1u) / 2u);
  } while (!done.load());
  producer.join();
  assert(shared.read(idle, total) && idle == 100000 && total == 200000);
  std::puts("Core 0 idle tick snapshots: PASS");
}
