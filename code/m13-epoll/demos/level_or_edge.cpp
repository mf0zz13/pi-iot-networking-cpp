// Ten bytes arrive once. Our handler reads only four per turn. Who gets the rest?
#include <fcntl.h>
#include <sys/epoll.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

void run(const std::string& name, std::uint32_t events) {
  int ends[2];
  if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, ends) < 0) {
    nk::throw_errno("socketpair");
  }
  const nk::UniqueFd ours(ends[0]), theirs(ends[1]);
  const nk::UniqueFd epoll(::epoll_create1(EPOLL_CLOEXEC));
  if (!epoll) nk::throw_errno("epoll_create1");
  epoll_event wanted{};
  wanted.events = events;
  if (::epoll_ctl(epoll.get(), EPOLL_CTL_ADD, ours.get(), &wanted) < 0) nk::throw_errno("epoll_ctl");

  std::cout << name << "\n";
  nk::send_all(theirs.get(), nk::as_bytes("0123456789"));
  for (int turn = 1; turn <= 4; ++turn) {
    epoll_event ready;
    const int count = ::epoll_wait(epoll.get(), &ready, 1, 50);   // wait 50 ms at most
    if (count < 0) nk::throw_errno("epoll_wait");
    if (count == 0) {
      std::cout << "  turn " << turn << ": nothing reported\n";
      continue;
    }
    char text[4];
    const ssize_t got = ::read(ours.get(), text, sizeof text);
    if (got < 0) nk::throw_errno("read");
    std::cout << "  turn " << turn << ": read '" << std::string(text, static_cast<std::size_t>(got)) << "'\n";
  }
}

int main() {
  try {
    run("level-triggered (the default)", EPOLLIN);
    run("edge-triggered (EPOLLET)", EPOLLIN | EPOLLET);
  } catch (const std::exception& problem) {
    std::cerr << "level_or_edge: " << problem.what() << "\n";
    return 1;
  }
}
