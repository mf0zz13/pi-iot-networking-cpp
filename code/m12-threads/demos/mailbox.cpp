// A mailbox with room for one reading. The sensor thread fills it, the main thread empties it.
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "nk/bench.hpp"

using namespace std::chrono_literals;

class Mailbox {
 public:
  void put(nk::Reading reading) {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return !slot_; });   // sleep until the box is empty
    slot_ = std::move(reading);
    changed_.notify_all();
  }

  nk::Reading take() {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return slot_.has_value(); });   // sleep until there is mail
    nk::Reading reading = std::move(*slot_);
    slot_.reset();
    changed_.notify_all();
    return reading;
  }

 private:
  std::mutex mutex_;                     // guards slot_
  std::optional<nk::Reading> slot_;
  std::condition_variable changed_;      // "slot_ is different now, look again"
};

int main() {
  constexpr int kReadings = 5;
  nk::Bench bench = nk::open_bench();
  Mailbox box;

  std::jthread sensor([&bench, &box] {   // the producer
    for (int i = 0; i < kReadings; ++i) {
      std::this_thread::sleep_for(500ms);
      box.put(bench.temperature->read());
    }
  });

  for (int i = 0; i < kReadings; ++i) {  // the consumer: this thread
    const nk::Reading reading = box.take();
    std::cout << reading.metric << " " << reading.value << " " << reading.unit << std::endl;
  }
}
