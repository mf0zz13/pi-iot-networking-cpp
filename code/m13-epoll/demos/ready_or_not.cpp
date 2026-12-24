// One poll() for two descriptors, then the answers of a socket that is not allowed to wait.
#include <fcntl.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <iostream>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/gpio.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

void look(int button_fd, int socket_fd) {
  std::array<pollfd, 2> waiting{{{button_fd, POLLIN, 0}, {socket_fd, POLLIN, 0}}};
  if (::poll(waiting.data(), waiting.size(), 0) < 0) nk::throw_errno("poll");
  std::cout << "button " << ((waiting[0].revents & POLLIN) != 0 ? "READY" : "quiet") << ", socket "
            << ((waiting[1].revents & POLLIN) != 0 ? "READY" : "quiet") << "\n";
}

void try_read(int fd) {
  std::array<std::uint8_t, 64> buffer;
  const ssize_t got = ::read(fd, buffer.data(), buffer.size());
  if (got > 0) {
    std::cout << "read: " << got << " bytes\n";
  } else if (got == 0) {
    std::cout << "read: 0, the other side has closed\n";
  } else if (errno == EAGAIN) {
    std::cout << "read: EAGAIN (" << std::strerror(errno) << ")\n";
  } else {
    nk::throw_errno("read");
  }
}

int main() {
  try {
    nk::FakeInput button;   // the fake from module 03, so that everybody sees the same output

    // Two sockets that are connected to each other: a conversation with both ends in our hand.
    int ends[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) < 0) nk::throw_errno("socketpair");
    const nk::UniqueFd ours(ends[0]);
    nk::UniqueFd theirs(ends[1]);

    std::cout << "-- one poll, two descriptors\n";
    look(button.fd(), ours.get());
    button.press();
    look(button.fd(), ours.get());
    nk::send_all(theirs.get(), nk::as_bytes("hello"));
    look(button.fd(), ours.get());

    std::cout << "-- reading without waiting\n";
    const int flags = ::fcntl(ours.get(), F_GETFL);
    if (flags < 0 || ::fcntl(ours.get(), F_SETFL, flags | O_NONBLOCK) < 0) nk::throw_errno("fcntl");
    try_read(ours.get());
    try_read(ours.get());   // a blocking socket would stop the program here, for ever

    std::cout << "-- writing without waiting, while nobody reads\n";
    const nk::Bytes block(150'000);
    while (true) {
      const ssize_t taken = ::send(ours.get(), block.data(), block.size(), MSG_NOSIGNAL);
      if (taken < 0) {
        if (errno != EAGAIN) nk::throw_errno("send");
        std::cout << "send: EAGAIN, the kernel's buffer is full\n";
        break;
      }
      std::cout << "send: took " << taken << " of " << block.size() << " bytes\n";
    }

    std::cout << "-- the other side stops talking\n";
    if (::shutdown(theirs.get(), SHUT_WR) < 0) nk::throw_errno("shutdown");
    try_read(ours.get());
  } catch (const std::exception& problem) {
    std::cerr << "ready_or_not: " << problem.what() << "\n";
    return 1;
  }
}
