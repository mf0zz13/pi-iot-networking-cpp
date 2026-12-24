// Shared by the tests of module 14.
#pragma once
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <iterator>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

#include <nktest.hpp>

#include "nk/address.hpp"
#include "nk/error.hpp"
#include "nk/tcp_server.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

// Like CHECK, but with an explanation in plain words.
inline void require(bool condition, const std::string& otherwise) {
  if (!condition) throw nktest::Failure{otherwise};
}

inline std::string ms(Clock::duration time) {
  return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(time).count()) + " ms";
}

// If a call of yours never returns, say so instead of waiting for ever.
class Watchdog {
 public:
  explicit Watchdog(std::string message) {
    // A new thread inherits the blocked signals. This one must block all of them, or it would
    // catch the signals that the tests send to your SignalFd, and the program would end.
    sigset_t all, before;
    sigfillset(&all);
    ::pthread_sigmask(SIG_BLOCK, &all, &before);
    thread_ = std::thread([this, message = std::move(message)] {
      std::unique_lock lock(mutex_);
      if (finished_.wait_for(lock, 40s, [this] { return done_; })) return;
      std::cout << "  FAIL  still not finished after 40 seconds. " << message << std::endl;
      ::_exit(1);
    });
    ::pthread_sigmask(SIG_SETMASK, &before, nullptr);
  }
  ~Watchdog() {
    {
      const std::lock_guard lock(mutex_);
      done_ = true;
    }
    finished_.notify_one();
    thread_.join();
  }
  Watchdog(const Watchdog&) = delete;
  Watchdog& operator=(const Watchdog&) = delete;

 private:
  std::mutex mutex_;
  std::condition_variable finished_;
  bool done_ = false;
  std::thread thread_;
};

// Waits up to 10 seconds, so a slow computer does not matter.
inline bool readable(int fd, std::chrono::milliseconds limit = 10s) {
  pollfd waiter{fd, POLLIN, 0};
  return ::poll(&waiter, 1, static_cast<int>(limit.count())) > 0;
}

// Runs the action, which must throw a std::system_error. Returns its errno value and message.
struct Problem {
  int code = 0;
  std::string message;
};
inline Problem problem_of(const std::function<void()>& action) {
  try {
    action();
  } catch (const std::system_error& e) {
    return {e.code().value(), e.what()};
  }
  return {0, "(no std::system_error was thrown)"};
}

inline std::size_t open_descriptors() {
  const std::filesystem::directory_iterator all("/proc/self/fd");
  return static_cast<std::size_t>(std::distance(begin(all), end(all)));
}

inline nk::UniqueFd start_connecting(const nk::SocketAddress& to) {
  nk::UniqueFd fd(::socket(to.family(), SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0));
  if (!fd) nk::throw_errno("test: socket");
  if (::connect(fd.get(), to.data(), to.length) < 0 && errno != EINPROGRESS) nk::throw_errno("test: connect");
  return fd;
}

// A port that ignores you, without leaving this machine: a listener whose queue is full. The same
// trick as demos/silent_port.cpp, but it asks the kernel whether the queue really is full.
class SilentPort {
 public:
  explicit SilentPort(const std::string& address = "127.0.0.1", std::uint16_t port = 0)
      : listener_(nk::tcp_listen(port, address, 0)), port_(nk::local_port(listener_.get())) {
    const auto self = nk::resolve(address, port_, SOCK_STREAM).front();
    for (int i = 0; i < 4; ++i) queue_.push_back(start_connecting(self));
    for (int i = 0; i < 1000; ++i) {
      tcp_info info{};
      socklen_t size = sizeof info;
      if (::getsockopt(listener_.get(), IPPROTO_TCP, TCP_INFO, &info, &size) < 0) nk::throw_errno("test: TCP_INFO");
      if (info.tcpi_unacked > info.tcpi_sacked) return;   // for a listener: in the queue > its size
      std::this_thread::sleep_for(10ms);
    }
    throw nktest::Failure{"test problem: could not make a silent port"};
  }
  std::uint16_t port() const { return port_; }

 private:
  nk::UniqueFd listener_;
  std::uint16_t port_;
  std::vector<nk::UniqueFd> queue_;
};

// A port that is certainly closed: it is reserved for us, but nobody listens on it.
class ClosedPort {
 public:
  explicit ClosedPort(const std::string& address = "127.0.0.1", std::uint16_t port = 0) {
    const auto self = nk::resolve(address, port, SOCK_STREAM).front();
    fd_.reset(::socket(self.family(), SOCK_STREAM | SOCK_CLOEXEC, 0));
    const int on = 1;
    if (!fd_ || ::setsockopt(fd_.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0 ||
        ::bind(fd_.get(), self.data(), self.length) < 0) nk::throw_errno("test: bind");
  }
  std::uint16_t port() const { return nk::local_port(fd_.get()); }
  nk::UniqueFd open() {   // from now on somebody listens
    if (::listen(fd_.get(), 8) < 0) nk::throw_errno("test: listen");
    return std::move(fd_);
  }

 private:
  nk::UniqueFd fd_;
};

// Changes the BadDay of a test program, and changes it back at the end of the scope.
template <class T>
class Mischief {
 public:
  Mischief(T& target, T today) : target_(target) { target_ = std::move(today); }
  ~Mischief() { target_ = T{}; }
  Mischief(const Mischief&) = delete;
  Mischief& operator=(const Mischief&) = delete;

 private:
  T& target_;
};
