// M13 — one thread that waits for many descriptors at once.
#pragma once
#include <sys/epoll.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <climits>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

// Level-triggered: as long as a descriptor is ready, every turn of the loop reports it again.
// A handler may therefore read a part of the data and leave the rest for the next turn.
//
// The loop does not own the descriptors. Call remove(fd) BEFORE you close one.
// Use an EventLoop from one thread only, and that includes stop().
class EventLoop {
 public:
  // Receives the epoll bits: EPOLLIN, EPOLLOUT, and also EPOLLERR and EPOLLHUP, which epoll
  // reports even if you did not ask for them.
  using Handler = std::function<void(std::uint32_t events)>;

  EventLoop() : epoll_(::epoll_create1(EPOLL_CLOEXEC)) {
    if (!epoll_) throw_errno("epoll_create1");
  }

  EventLoop(const EventLoop&) = delete;              // connections keep a reference to their loop
  EventLoop& operator=(const EventLoop&) = delete;

  // GIVEN. Throws system_error EEXIST if fd is already in the loop.
  void add(int fd, std::uint32_t events, Handler handler) {
    const std::uint32_t generation = ++last_generation_;
    control(EPOLL_CTL_ADD, fd, events, generation);
    entries_[fd] = Entry{generation, std::make_shared<Handler>(std::move(handler))};
  }

  // GIVEN. Throws system_error ENOENT if fd is not in the loop.
  void modify(int fd, std::uint32_t events) {
    const auto it = entries_.find(fd);
    if (it == entries_.end()) {
      errno = ENOENT;
      throw_errno("EventLoop::modify");
    }
    control(EPOLL_CTL_MOD, fd, events, it->second.generation);
  }

  // Removing a descriptor that is not in the loop does nothing. The error of epoll_ctl is
  // ignored on purpose: if fd was closed too early, the kernel has already forgotten it.
  void remove(int fd) {
    // TODO 3: if fd has an entry, take it off the kernel's list (EPOLL_CTL_DEL) and erase the
    //         entry. Before you erase, move the entry's handler into a local shared_ptr: the
    //         handler must be destroyed last, when the map is in order again.
    throw std::logic_error("TODO 3: EventLoop::remove, descriptor " + std::to_string(fd));
  }

  // Waits until something is ready, at most `timeout` (negative = for ever), and calls the
  // handlers. Returns false if nothing happened. An exception from a handler comes out here;
  // events that were not handled yet are not lost, the next turn reports them again.
  bool run_once(std::chrono::milliseconds timeout) {
    std::array<epoll_event, 64> ready;
    const auto wait_ms = std::clamp<std::chrono::milliseconds::rep>(timeout.count(), -1, INT_MAX);
    const int count = ::epoll_wait(epoll_.get(), ready.data(), static_cast<int>(ready.size()),
                                   static_cast<int>(wait_ms));
    if (count < 0) {
      if (errno == EINTR) return false;   // a signal woke us up: nothing is ready
      throw_errno("epoll_wait");
    }
    bool handled = false;
    for (int i = 0; i < count; ++i) {
      const epoll_event& event = ready[static_cast<std::size_t>(i)];
      // TODO 4: event.data.u64 is the key that control() (below) built: the generation in the
      //         upper 32 bits, the descriptor in the lower 32.
      //         - Find the entry of that descriptor. `ready` is a snapshot, and an earlier
      //           handler of this turn may have removed the entry, or replaced it by a newer
      //           one with the same number. In both cases skip this event.
      //         - Call the handler with event.events. It may remove itself, so hold a
      //           shared_ptr to it while it runs.
      //         - Remember in `handled` that something happened.
      throw std::logic_error("TODO 4: EventLoop::run_once, events " + std::to_string(event.events));
    }
    return handled;
  }

  // Runs until a handler calls stop(). The events of the current turn are still finished.
  void run() {
    while (!stopping_) run_once(std::chrono::milliseconds(-1));
    stopping_ = false;   // so that the loop can run again
  }

  void stop() { stopping_ = true; }

 private:
  struct Entry {
    std::uint32_t generation;
    std::shared_ptr<Handler> handler;
  };

  // GIVEN. Adds or changes one descriptor on the kernel's list.
  void control(int operation, int fd, std::uint32_t events, std::uint32_t generation) {
    // epoll gives us back 64 bits of our choice with every event: which descriptor, and which
    // registration of it.
    epoll_event event{};
    event.events = events;
    event.data.u64 = std::uint64_t{generation} << 32 | static_cast<std::uint32_t>(fd);
    if (::epoll_ctl(epoll_.get(), operation, fd, &event) < 0) throw_errno("epoll_ctl");
  }

  UniqueFd epoll_;
  std::unordered_map<int, Entry> entries_;
  std::uint32_t last_generation_ = 0;
  bool stopping_ = false;
};

}  // namespace nk
