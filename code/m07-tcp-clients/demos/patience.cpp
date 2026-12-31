// Waits for data, but not for ever.
//   patience IP PORT TIMEOUT_MS          for example: patience 127.0.0.1 9000 1500
#include <sys/socket.h>
#include <sys/time.h>  // timeval

#include <cerrno>
#include <chrono>
#include <exception>
#include <iostream>

#include "call.hpp"
#include "nk/bytes.hpp"

using Clock = std::chrono::steady_clock;

void limit_waiting(int fd, std::chrono::milliseconds limit) {
  timeval tv{};
  tv.tv_sec = limit.count() / 1000;           // whole seconds
  tv.tv_usec = limit.count() % 1000 * 1000;   // the rest, in MICROseconds
  if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) != 0) nk::throw_errno("SO_RCVTIMEO");
}

void listen_until_bored(int fd) {
  nk::Bytes buffer(1024);
  int silences = 0;
  while (silences < 3) {
    const auto start = Clock::now();
    const ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
    const int error = errno;   // save it: the clock and std::cout may change it
    const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
    std::cout << "after " << waited.count() << " ms: ";

    if (received > 0) {
      std::cout << received << " bytes" << std::endl;
      silences = 0;
    } else if (received == 0) {
      std::cout << "the other side has finished" << std::endl;
      return;
    } else if (error == EAGAIN) {
      std::cout << "nothing" << std::endl;
      ++silences;
    } else {
      errno = error;
      nk::throw_errno("recv");
    }
  }
  std::cout << "three silences in a row: giving up\n";
}

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "usage: patience IP PORT TIMEOUT_MS\n";
    return 2;
  }
  try {
    const nk::UniqueFd fd = call(argv[1], argv[2]);
    limit_waiting(fd.get(), std::chrono::milliseconds(parse_number(argv[3], 1, 60'000)));
    listen_until_bored(fd.get());
  } catch (const std::exception& problem) {
    std::cerr << "patience: " << problem.what() << "\n";
    return 1;
  }
}
