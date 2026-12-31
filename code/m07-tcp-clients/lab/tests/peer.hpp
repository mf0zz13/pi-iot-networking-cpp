// The other side of the conversation, for the tests. You do not need to read this yet: it is a
// small TCP server, and module 08 teaches you to write a better one.
#pragma once
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

#include <csignal>
#include <cstring>
#include <filesystem>
#include <functional>
#include <iterator>
#include <nktest.hpp>
#include <string>
#include <system_error>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

namespace testpeer {

// If a call of yours never returns, say so instead of waiting for ever.
class Watchdog {
 public:
  explicit Watchdog(const char* message, unsigned seconds = 10) {
    text() = message;
    std::signal(SIGALRM, [](int) {
      const char* parts[] = {"  FAIL  still not finished after 10 seconds. ", text(), "\n"};
      for (const char* part : parts) {
        if (::write(STDOUT_FILENO, part, std::strlen(part)) < 0) break;
      }
      ::_exit(1);
    });
    ::alarm(seconds);
  }
  ~Watchdog() { ::alarm(0); }
  Watchdog(const Watchdog&) = delete;
  Watchdog& operator=(const Watchdog&) = delete;

 private:
  static const char*& text() {
    static const char* message = "";
    return message;
  }
};

// Waits for visitors on a free port that the kernel picks.
class Listener {
 public:
  Listener() {
    sockaddr_in mine{};
    mine.sin_family = AF_INET;
    mine.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    fd_.reset(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!fd_ || ::bind(fd_.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0 ||
        ::listen(fd_.get(), 8) != 0) {
      nk::throw_errno("test peer: listen");
    }
    socklen_t size = sizeof mine;
    ::getsockname(fd_.get(), reinterpret_cast<sockaddr*>(&mine), &size);
    port_ = ntohs(mine.sin_port);
  }

  std::uint16_t port() const { return port_; }
  nk::UniqueFd accept() const {
    nk::UniqueFd visitor(::accept4(fd_.get(), nullptr, nullptr, SOCK_CLOEXEC));
    if (!visitor) nk::throw_errno("test peer: accept");
    return visitor;
  }

 private:
  nk::UniqueFd fd_;
  std::uint16_t port_ = 0;
};

// Two connected ends, made without any code of the lab.
struct Pair {
  nk::UniqueFd mine, theirs;
  Pair() {
    const Listener listener;
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_port = htons(listener.port());
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    mine.reset(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (::connect(mine.get(), reinterpret_cast<const sockaddr*>(&to), sizeof to) != 0) {
      nk::throw_errno("test peer: connect");
    }
    theirs = listener.accept();
  }
};

inline std::size_t open_descriptors() {
  const std::filesystem::directory_iterator all("/proc/self/fd");
  return static_cast<std::size_t>(std::distance(begin(all), end(all)));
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
  return {};
}

inline void expect(bool good, const std::string& otherwise) {
  if (!good) throw nktest::Failure{otherwise};
}

// The action must throw a std::system_error with this errno value and this text in front.
inline void expect_error(int code, const std::string& what, const std::function<void()>& action) {
  const Problem problem = problem_of(action);
  const std::string wanted = what + ": " + std::strerror(code);
  if (problem.code == code && problem.message == wanted) return;
  throw nktest::Failure{"expected a system_error \"" + wanted + "\", but got " +
                        (problem.message.empty() ? "none" : "\"" + problem.message + "\"")};
}

}  // namespace testpeer
