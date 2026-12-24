// A sender that never waits, in front of a reader that takes its time.
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

class OutBox {
 public:
  OutBox(int epoll, int fd) : epoll_(epoll), fd_(fd) {
    epoll_event wanted{};   // events = 0: watch it, but for nothing at the moment
    if (::epoll_ctl(epoll_, EPOLL_CTL_ADD, fd_, &wanted) < 0) nk::throw_errno("epoll_ctl add");
  }

  void send(nk::ByteView data) {
    waiting_.insert(waiting_.end(), data.begin(), data.end());   // to the back of the queue
    flush();
  }

  // Offers the front of the queue to the kernel and keeps what it does not take.
  void flush() {
    if (!waiting_.empty()) {
      const ssize_t taken = ::send(fd_, waiting_.data(), waiting_.size(), MSG_NOSIGNAL);
      if (taken < 0 && errno != EAGAIN) nk::throw_errno("send");
      if (taken > 0) waiting_.erase(waiting_.begin(), waiting_.begin() + taken);
    }
    // Ask "tell me when there is room" only while something is waiting.
    std::uint32_t interest = 0;
    if (!waiting_.empty()) interest = EPOLLOUT;
    ask(interest);
  }

  void ask(std::uint32_t events) {
    epoll_event wanted{};
    wanted.events = events;
    if (::epoll_ctl(epoll_, EPOLL_CTL_MOD, fd_, &wanted) < 0) nk::throw_errno("epoll_ctl mod");
  }

  std::size_t waiting() const { return waiting_.size(); }

 private:
  int epoll_;
  int fd_;
  nk::Bytes waiting_;
};

// How often does epoll wake us within 50 ms, although we have nothing to send?
int count_wakeups(int epoll) {
  const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(50);
  int wakeups = 0;
  epoll_event ready;
  while (std::chrono::steady_clock::now() < end) {
    if (::epoll_wait(epoll, &ready, 1, 50) > 0) ++wakeups;
  }
  return wakeups;
}

int main() {
  try {
    int ends[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, ends) < 0) {
      nk::throw_errno("socketpair");
    }
    const nk::UniqueFd ours(ends[0]), reader(ends[1]);
    const nk::UniqueFd epoll(::epoll_create1(EPOLL_CLOEXEC));
    if (!epoll) nk::throw_errno("epoll_create1");

    OutBox box(epoll.get(), ours.get());
    box.send(nk::Bytes(1'000'000));
    std::cout << "send() came back at once, " << box.waiting() << " bytes are still waiting\n";

    nk::Bytes buffer(200'000);
    std::size_t received = 0;
    for (int turn = 1; box.waiting() > 0; ++turn) {
      // The slow reader takes a little ...
      const ssize_t got = ::read(reader.get(), buffer.data(), buffer.size());
      if (got > 0) received += static_cast<std::size_t>(got);
      // ... and as soon as the kernel has room, epoll tells the sender.
      epoll_event ready;
      if (::epoll_wait(epoll.get(), &ready, 1, 0) > 0) box.flush();
      std::cout << "turn " << turn << ": reader has " << received << ", waiting " << box.waiting() << "\n";
    }

    std::cout << "idle, interest 0:        " << count_wakeups(epoll.get()) << " wakeups in 50 ms\n";
    box.ask(EPOLLOUT);
    std::cout << "idle, EPOLLOUT left on:  " << count_wakeups(epoll.get()) << " wakeups in 50 ms\n";
  } catch (const std::exception& problem) {
    std::cerr << "slow_reader: " << problem.what() << "\n";
    return 1;
  }
}
