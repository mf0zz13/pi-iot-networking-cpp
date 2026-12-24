// Only listens. Without keepalive it would never notice that the other machine has gone.
//   quiet_line HOST PORT
#include <netinet/in.h>
#include <netinet/tcp.h>   // TCP_KEEPIDLE and its friends
#include <sys/socket.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/tcp.hpp"

void set_option(int fd, int level, int option, int value) {
  if (::setsockopt(fd, level, option, &value, sizeof value) < 0) nk::throw_errno("setsockopt");
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: quiet_line HOST PORT\n";
    return 2;
  }
  const auto start = std::chrono::steady_clock::now();
  const auto seconds = [&] {
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start)
        .count();
  };
  try {
    const nk::UniqueFd fd =
        nk::tcp_connect(argv[1], static_cast<std::uint16_t>(std::stoi(argv[2])));
    set_option(fd.get(), IPPROTO_TCP, TCP_KEEPIDLE, 5);    // first probe after 5 s of silence
    set_option(fd.get(), IPPROTO_TCP, TCP_KEEPINTVL, 2);   // then one every 2 s
    set_option(fd.get(), IPPROTO_TCP, TCP_KEEPCNT, 3);     // 3 without an answer: give up
    set_option(fd.get(), SOL_SOCKET, SO_KEEPALIVE, 1);     // and switch the whole thing on
    std::cout << "connected, listening" << std::endl;

    std::array<std::uint8_t, 1024> buffer;
    while (const std::size_t count = nk::recv_some(fd.get(), buffer)) {
      std::cout << "after " << seconds() << " s: " << count << " bytes" << std::endl;
    }
    std::cout << "after " << seconds() << " s: the other side closed" << std::endl;
  } catch (const std::exception& problem) {
    std::cout << "after " << seconds() << " s: " << problem.what() << std::endl;
    return 1;
  }
}
