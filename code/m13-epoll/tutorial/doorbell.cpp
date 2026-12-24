// A doorbell for the network. Press the button, and everybody who is connected hears it.
//   doorbell [bind-address] [port]
// One thread and one epoll serve the button and all visitors. Green LED: somebody is listening.
// Simulation (NK_SIM=1): Enter presses the button.
#include <fcntl.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <iostream>
#include <iterator>
#include <map>
#include <string>
#include <system_error>
#include <utility>

#include "nk/bench.hpp"
#include "nk/error.hpp"
#include "nk/tcp_server.hpp"
#include "nk/unique_fd.hpp"

constexpr int kKeyboard = 0;                        // standard input
constexpr std::size_t kMaxWaiting = 64 * 1024;      // bytes per visitor
constexpr std::size_t kMaxVisitors = 100;

struct Visitor {
  nk::UniqueFd fd;
  std::string waiting;   // text the kernel has not taken yet
};

void do_not_wait(int fd) {
  const int flags = ::fcntl(fd, F_GETFL);
  if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) nk::throw_errno("fcntl");
}

// operation: EPOLL_CTL_ADD for a new descriptor, EPOLL_CTL_MOD to change what we wait for.
void watch(int epoll, int operation, int fd, std::uint32_t events) {
  epoll_event wanted{};
  wanted.events = events;
  wanted.data.fd = fd;
  if (::epoll_ctl(epoll, operation, fd, &wanted) < 0) nk::throw_errno("epoll_ctl");
}

// Hands over as much as the kernel takes. Returns false when this visitor must go.
bool flush(int epoll, Visitor& visitor) {
  if (!visitor.waiting.empty()) {
    const ssize_t taken =
        ::send(visitor.fd.get(), visitor.waiting.data(), visitor.waiting.size(), MSG_NOSIGNAL);
    if (taken < 0 && errno != EAGAIN && errno != EINTR) return false;
    if (taken > 0) visitor.waiting.erase(0, static_cast<std::size_t>(taken));
  }
  if (visitor.waiting.size() > kMaxWaiting) return false;   // this one does not listen
  std::uint32_t events = EPOLLIN;
  if (!visitor.waiting.empty()) events |= EPOLLOUT;
  watch(epoll, EPOLL_CTL_MOD, visitor.fd.get(), events);
  return true;
}

// Visitors have nothing to say to a doorbell. We read only to notice that they leave.
bool still_there(int fd) {
  std::array<char, 1024> ignored;
  const ssize_t got = ::read(fd, ignored.data(), ignored.size());
  if (got < 0) return errno == EAGAIN || errno == EINTR;
  return got > 0;
}

class Doorbell {
 public:
  Doorbell(nk::Bench& bench, nk::UniqueFd listener)
      : bench_(bench), listener_(std::move(listener)), epoll_(::epoll_create1(EPOLL_CLOEXEC)) {
    if (!epoll_) nk::throw_errno("epoll_create1");
    do_not_wait(listener_.get());
    watch(epoll_.get(), EPOLL_CTL_ADD, listener_.get(), EPOLLIN);
    watch(epoll_.get(), EPOLL_CTL_ADD, bench_.button->fd(), EPOLLIN);
    if (bench_.simulated) watch(epoll_.get(), EPOLL_CTL_ADD, kKeyboard, EPOLLIN);
  }

  void run() {
    while (true) {
      std::array<epoll_event, 16> ready;
      const int count = ::epoll_wait(epoll_.get(), ready.data(), static_cast<int>(ready.size()), -1);
      if (count < 0) {
        if (errno == EINTR) continue;
        nk::throw_errno("epoll_wait");
      }
      for (int i = 0; i < count; ++i) {
        const epoll_event& event = ready[static_cast<std::size_t>(i)];
        const int fd = event.data.fd;
        if (fd == bench_.button->fd()) {
          on_button();
        } else if (fd == listener_.get()) {
          on_visitor();
        } else if (bench_.simulated && fd == kKeyboard) {
          on_keyboard();
        } else {
          on_client(fd, event.events);
        }
      }
    }
  }

 private:
  void on_button() {
    while (const auto event = bench_.button->read_event()) {
      if (!event->pressed) continue;
      ++rings_;
      std::cout << "ring " << rings_ << " for " << visitors_.size() << std::endl;
      ring("ding dong " + std::to_string(rings_) + "\n");
    }
  }

  void ring(const std::string& text) {
    for (auto it = visitors_.begin(); it != visitors_.end();) {
      const auto next = std::next(it);   // drop() may erase the entry we stand on
      it->second.waiting += text;
      if (!flush(epoll_.get(), it->second)) drop(it->first, "does not keep up");
      it = next;
    }
  }

  void on_visitor() {
    try {
      nk::Accepted visitor = nk::tcp_accept(listener_.get());
      if (visitors_.size() == kMaxVisitors) return;   // `visitor` closes itself: we are full
      const int number = visitor.fd.get();
      do_not_wait(number);
      watch(epoll_.get(), EPOLL_CTL_ADD, number, EPOLLIN);
      visitors_.emplace(number, Visitor{std::move(visitor.fd), ""});
      std::cout << "+ " << visitor.peer.to_string() << ", listening: " << visitors_.size() << std::endl;
      bench_.green->set(true);
    } catch (const std::system_error& problem) {
      if (problem.code().value() != EAGAIN) throw;   // EAGAIN: the visitor left before we looked
    }
  }

  void on_client(int fd, std::uint32_t events) {
    const auto found = visitors_.find(fd);
    if (found == visitors_.end()) return;   // dropped earlier in this turn
    if ((events & ~static_cast<std::uint32_t>(EPOLLOUT)) != 0 && !still_there(fd)) {
      drop(fd, "left");
    } else if ((events & EPOLLOUT) != 0 && !flush(epoll_.get(), found->second)) {
      drop(fd, "broke");
    }
  }

  void on_keyboard() {
    char text[64];
    if (::read(kKeyboard, text, sizeof text) <= 0) {   // Ctrl-D: no more presses
      ::epoll_ctl(epoll_.get(), EPOLL_CTL_DEL, kKeyboard, nullptr);
      return;
    }
    auto& fake = static_cast<nk::FakeInput&>(*bench_.button);
    fake.press();
    fake.release();
  }

  void drop(int fd, const char* reason) {
    visitors_.erase(fd);   // closes the socket, and that takes it off the epoll list
    std::cout << "- visitor " << fd << " " << reason << ", listening: " << visitors_.size() << std::endl;
    if (visitors_.empty()) bench_.green->set(false);
  }

  nk::Bench& bench_;
  nk::UniqueFd listener_;
  nk::UniqueFd epoll_;
  std::map<int, Visitor> visitors_;
  int rings_ = 0;
};

int main(int argc, char** argv) {
  try {
    const std::string bind_address = argc > 1 ? argv[1] : "127.0.0.1";
    const auto port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 5131);
    nk::Bench bench = nk::open_bench();
    Doorbell bell(bench, nk::tcp_listen(port, bind_address));
    std::cout << "doorbell on " << bind_address << ":" << port << std::endl;
    bell.run();
  } catch (const std::exception& problem) {
    std::cerr << "doorbell: " << problem.what() << "\n";
    return 1;
  }
}
