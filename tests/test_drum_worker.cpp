#include "src/audio/drum_worker.h"

#include <cassert>
#include <cstdint>
#include <type_traits>
#if defined(GROOVEPUTER_DUAL_HOST)
#include <future>
#include <thread>
#endif

static_assert(!std::is_copy_constructible<DrumWorker>::value);
static_assert(!std::is_move_constructible<DrumWorker>::value);

struct Block {
  uint32_t input = 0;
  uint32_t output = 0;
  uint32_t count = 0;
};

static void render(void* context) {
  auto& block = *static_cast<Block*>(context);
  block.output = block.input * 17 + 3;
  ++block.count;
}

int main() {
  Block block;
  {
    DrumWorker worker;
    assert(!worker.ready());
    assert(!worker.submit(render, &block));
    worker.join();
#if defined(GROOVEPUTER_DUAL_HOST)
    assert(worker.begin() && worker.begin());
    assert(worker.ready());
    assert(!worker.submit(nullptr, &block));

    // Hold a real job on the worker while the producer tries to overwrite it.
    struct Gate {
      std::promise<std::thread::id> started;
      std::promise<void> release;
      std::promise<void> finished;
    } gate;
    assert(worker.submit([](void* ptr) {
      auto& g = *static_cast<Gate*>(ptr);
      g.started.set_value(std::this_thread::get_id());
      g.release.get_future().wait();
      g.finished.set_value();
    }, &gate));
    assert(gate.started.get_future().get() != std::this_thread::get_id());
    assert(!worker.submit(render, &block));
    gate.release.set_value();
    gate.finished.get_future().wait();
    assert(!worker.submit(render, &block));  // Already done, not collected.
    worker.join();
    worker.join();
    assert(block.count == 0);

    // Reuse caller-owned scratch with a distinct value every time.
    for (uint32_t i = 1; i <= 4096; ++i) {
      block.input = i;
      assert(worker.submit(render, &block));
      worker.join();
      assert(block.output == 17 * i + 3 && block.count == i);
    }
    assert(worker.submit(render, &block));  // Destruction also waits.
#else
    assert(!worker.begin() && !worker.ready());
    assert(!worker.submit(render, &block));
    worker.join();
#endif
  }
#if defined(GROOVEPUTER_DUAL_HOST)
  assert(block.count == 4097);
#else
  assert(block.count == 0);
#endif
}
