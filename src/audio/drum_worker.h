#pragma once

#if defined(ESP32) || defined(ESP_PLATFORM)
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#elif defined(GROOVEPUTER_DUAL_HOST)
#include <condition_variable>
#include <mutex>
#include <system_error>
#include <thread>
#endif

// One producer (AudioTask), one job. After a successful submit the worker
// owns the context and its drum state until join, even if the deadline passes.
// A rejected job remains with the caller and can be rendered inline.
class DrumWorker {
  struct Job {
    void (*run)(void*);
    void* context;
  };

public:
  DrumWorker() = default;
  DrumWorker(const DrumWorker&) = delete;
  DrumWorker& operator=(const DrumWorker&) = delete;

#if defined(ESP32) || defined(ESP_PLATFORM)
  // The firmware instance and all of its RTOS storage have static lifetime.
  bool begin() {
    if (ready()) return true;
    if (configNUMBER_OF_CORES < 2) return false;
    jobs_ = xQueueCreateStatic(1, sizeof(Job), slot_, &queueStorage_);
    done_ = xSemaphoreCreateBinaryStatic(&doneStorage_);
    if (!jobs_ || !done_) return false;
    // Pin before the first floating-point operation. MIDI on CPU0 has
    // priority 2 and can preempt rendering. No lock is held in the callback.
    task_ = xTaskCreateStaticPinnedToCore(taskEntry, "DrumWorker", sizeof(stack_),
                                          this, 1, stack_, &taskStorage_, 0);
    return ready();
  }

  bool ready() const { return task_ != nullptr; }

  bool submit(void (*fn)(void*), void* context) {
    if (!fn || !ready() || inFlight_) return false;
    const Job job{fn, context};
    inFlight_ = xQueueSend(jobs_, &job, 0) == pdTRUE;
    return inFlight_;
  }

  void join() {
    if (!inFlight_) return;
    // A timeout cannot reclaim buffers from a still-running task. Block
    // again if the wait was interrupted. Never consume AudioTask notifications.
    while (xSemaphoreTake(done_, portMAX_DELAY) != pdTRUE) {}
    inFlight_ = false;
  }

private:
  static void taskEntry(void* self) {
    auto& worker = *static_cast<DrumWorker*>(self);
    for (;;) {
      Job job;
      if (xQueueReceive(worker.jobs_, &job, portMAX_DELAY) != pdTRUE) continue;
      job.run(job.context);
      const BaseType_t sent = xSemaphoreGive(worker.done_);
      configASSERT(sent == pdTRUE);
      (void)sent;
    }
  }

  // ESP-IDF stack depth is in bytes. Keep stack, TCB and both synchronization
  // objects in the static instance. The queue copies only the job descriptor.
  alignas(portBYTE_ALIGNMENT) StackType_t stack_[4096 / sizeof(StackType_t)]{};
  StaticTask_t taskStorage_{};
  StaticQueue_t queueStorage_{};
  StaticSemaphore_t doneStorage_{};
  uint8_t slot_[sizeof(Job)]{};
  QueueHandle_t jobs_ = nullptr;
  SemaphoreHandle_t done_ = nullptr;
  TaskHandle_t task_ = nullptr;
  bool inFlight_ = false;  // producer only

#elif defined(GROOVEPUTER_DUAL_HOST)
  ~DrumWorker() {
    if (!ready()) return;
    join();
    {
      std::lock_guard<std::mutex> lock(mutex_);
      stop_ = true;
    }
    changed_.notify_one();
    thread_.join();
  }

  bool begin() {
    if (ready()) return true;
    try {
      thread_ = std::thread(&DrumWorker::run, this);
    } catch (const std::system_error&) {
      return false;
    }
    return true;
  }

  bool ready() const { return thread_.joinable(); }

  bool submit(void (*fn)(void*), void* context) {
    if (!fn || !ready() || inFlight_) return false;
    {
      std::lock_guard<std::mutex> lock(mutex_);
      job_ = {fn, context};
      inFlight_ = true;
    }
    changed_.notify_one();
    return true;
  }

  void join() {
    if (!inFlight_) return;
    std::unique_lock<std::mutex> lock(mutex_);
    changed_.wait(lock, [this] { return !job_.run; });
    inFlight_ = false;
  }

private:
  void run() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
      changed_.wait(lock, [this] { return job_.run || stop_; });
      if (stop_) return;
      const Job job = job_;
      lock.unlock();
      job.run(job.context);
      lock.lock();
      job_ = {};
      changed_.notify_one();
    }
  }

  std::thread thread_;
  std::mutex mutex_;
  std::condition_variable changed_;
  Job job_{};
  bool inFlight_ = false;  // producer only
  bool stop_ = false;

#else
  bool begin() { return false; }
  bool ready() const { return false; }
  bool submit(void (*)(void*), void*) { return false; }
  void join() {}
#endif
};
