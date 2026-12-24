// A small event loop: every descriptor brings its own handler.
// The button switches the yellow LED. Type q and Enter to stop.
// In the simulation, Enter alone presses the fake button.
#include <sys/epoll.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <functional>
#include <iostream>
#include <map>
#include <string_view>
#include <utility>

#include "nk/bench.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

class MiniLoop {
 public:
  using Handler = std::function<void(std::uint32_t events)>;

  MiniLoop() : epoll_(::epoll_create1(EPOLL_CLOEXEC)) {
    if (!epoll_) nk::throw_errno("epoll_create1");
  }

  void add(int fd, std::uint32_t events, Handler handler) {
    epoll_event wanted{};
    wanted.events = events;
    wanted.data.fd = fd;
    if (::epoll_ctl(epoll_.get(), EPOLL_CTL_ADD, fd, &wanted) < 0) nk::throw_errno("epoll_ctl");
    handlers_[fd] = std::move(handler);
  }

  void remove(int fd) {
    ::epoll_ctl(epoll_.get(), EPOLL_CTL_DEL, fd, nullptr);
    handlers_.erase(fd);
  }

  void run() {
    while (!stopping_) turn();
  }
  void stop() { stopping_ = true; }

 private:
  void turn() {
    std::array<epoll_event, 16> ready;
    const int count = ::epoll_wait(epoll_.get(), ready.data(), static_cast<int>(ready.size()), -1);
    if (count < 0) {
      if (errno == EINTR) return;
      nk::throw_errno("epoll_wait");
    }
    for (int i = 0; i < count; ++i) {
      const epoll_event& event = ready[static_cast<std::size_t>(i)];
      const auto found = handlers_.find(event.data.fd);
      if (found == handlers_.end()) continue;   // an earlier handler of this turn removed it
      const Handler handler = found->second;    // a copy: the handler may remove itself
      handler(event.events);
    }
  }

  nk::UniqueFd epoll_;
  std::map<int, Handler> handlers_;
  bool stopping_ = false;
};

int main() {
  try {
    nk::Bench bench = nk::open_bench();
    MiniLoop loop;
    int presses = 0;

    loop.add(bench.button->fd(), EPOLLIN, [&bench, &presses](std::uint32_t) {
      while (const auto event = bench.button->read_event()) {
        if (!event->pressed) continue;   // letting go is an event too
        bench.yellow->set(!bench.yellow->get());
        std::cout << "press " << ++presses << std::endl;
      }
    });

    constexpr int keyboard = 0;   // standard input is a descriptor like any other
    loop.add(keyboard, EPOLLIN, [&bench, &loop](std::uint32_t) {
      char text[64];
      const ssize_t got = ::read(keyboard, text, sizeof text);
      if (got < 0) nk::throw_errno("read keyboard");
      const std::string_view typed(text, static_cast<std::size_t>(got));
      if (got == 0 || typed.starts_with('q')) {
        std::cout << "stopping" << std::endl;
        return loop.stop();
      }
      if (bench.simulated) {
        auto& fake = static_cast<nk::FakeInput&>(*bench.button);   // safe: simulated says so
        fake.press();
        fake.release();
      }
    });

    std::cout << "waiting for the button and the keyboard" << std::endl;
    loop.run();
    bench.yellow->set(false);
  } catch (const std::exception& problem) {
    std::cerr << "mini_loop: " << problem.what() << "\n";
    return 1;
  }
}
