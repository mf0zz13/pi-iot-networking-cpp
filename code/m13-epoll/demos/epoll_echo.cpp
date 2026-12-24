// An echo server for many clients at once, in one thread, with epoll by hand.
//   epoll_echo [port]        stop it with Ctrl-C
#include <fcntl.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <iostream>
#include <map>
#include <string>
#include <system_error>
#include <utility>

#include "nk/error.hpp"
#include "nk/tcp_server.hpp"
#include "nk/unique_fd.hpp"

void do_not_wait(int fd) {
  const int flags = ::fcntl(fd, F_GETFL);
  if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) nk::throw_errno("fcntl");
}

// Puts fd on the kernel's list. With every event we get data.fd back unchanged.
void watch(int epoll, int fd) {
  epoll_event wanted{};
  wanted.events = EPOLLIN;
  wanted.data.fd = fd;
  if (::epoll_ctl(epoll, EPOLL_CTL_ADD, fd, &wanted) < 0) nk::throw_errno("epoll_ctl");
}

// Returns false when the client has gone.
bool echo_once(int fd) {
  std::array<std::uint8_t, 1024> buffer;
  const ssize_t got = ::read(fd, buffer.data(), buffer.size());
  if (got < 0) return errno == EAGAIN || errno == EINTR;
  if (got == 0) return false;
  // What the kernel does not take now is lost. Lesson 5 repairs that.
  return ::send(fd, buffer.data(), static_cast<std::size_t>(got), MSG_NOSIGNAL) >= 0 || errno == EAGAIN;
}

int main(int argc, char** argv) {
  try {
    const auto port = static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 5130);
    const nk::UniqueFd listener = nk::tcp_listen(port);
    do_not_wait(listener.get());

    const nk::UniqueFd epoll(::epoll_create1(EPOLL_CLOEXEC));
    if (!epoll) nk::throw_errno("epoll_create1");
    watch(epoll.get(), listener.get());
    std::cout << "echo server on 127.0.0.1:" << nk::local_port(listener.get()) << std::endl;

    std::map<int, nk::UniqueFd> clients;   // descriptor number → its owner
    while (true) {
      std::array<epoll_event, 16> ready;
      const int count = ::epoll_wait(epoll.get(), ready.data(), static_cast<int>(ready.size()), -1);
      if (count < 0) {
        if (errno == EINTR) continue;
        nk::throw_errno("epoll_wait");
      }
      for (int i = 0; i < count; ++i) {
        const int fd = ready[static_cast<std::size_t>(i)].data.fd;
        if (fd == listener.get()) {
          try {
            nk::Accepted visitor = nk::tcp_accept(listener.get());
            const int number = visitor.fd.get();
            do_not_wait(number);
            watch(epoll.get(), number);
            clients.emplace(number, std::move(visitor.fd));
            std::cout << "+ client " << number << ", now " << clients.size() << std::endl;
          } catch (const std::system_error& problem) {
            if (problem.code().value() != EAGAIN) throw;   // EAGAIN: the visitor left already
          }
        } else if (!echo_once(fd)) {
          clients.erase(fd);   // closes it, and closing takes it off the kernel's list
          std::cout << "- client " << fd << ", now " << clients.size() << std::endl;
        }
      }
    }
  } catch (const std::exception& problem) {
    std::cerr << "epoll_echo: " << problem.what() << "\n";
    return 1;
  }
}
