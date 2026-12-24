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

  // Throws system_error EEXIST if fd is already in the loop.
  void add(int fd, std::uint32_t events, Handler handler) {
    const std::uint32_t generation = ++last_generation_;
    control(EPOLL_CTL_ADD, fd, events, generation);
    entries_[fd] = Entry{generation, std::make_shared<Handler>(std::move(handler))};
  }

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
    const auto it = entries_.find(fd);
    if (it == entries_.end()) return;
    ::epoll_ctl(epoll_.get(), EPOLL_CTL_DEL, fd, nullptr);
    // Take the handler out of the map first, let it be destroyed last: its destructor may
    // run code that calls remove() for another descriptor.
    const std::shared_ptr<Handler> keep = std::move(it->second.handler);
    entries_.erase(it);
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
      const std::uint64_t key = ready[static_cast<std::size_t>(i)].data.u64;
      const auto it = entries_.find(static_cast<int>(key & 0xFFFFFFFF));
      // `ready` is a snapshot, and an earlier handler in this very loop may have changed the
      // world: removed this descriptor, or even closed it and opened another one that got the
      // same number. The generation tells the old registration from the new one.
      if (it == entries_.end() || it->second.generation != key >> 32) continue;
      // Hold on to the handler while it runs, because it may remove itself.
      const std::shared_ptr<Handler> handler = it->second.handler;
      (*handler)(ready[static_cast<std::size_t>(i)].events);
      handled = true;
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
