// Prints what each single recv() returns.
//   chunks IP PORT [WAIT_MS] [BUFFER_SIZE]
// WAIT_MS: sleep this long after connecting, before the first recv (default 0).
// BUFFER_SIZE: the most that one recv may bring (default 4096).
#include <sys/socket.h>

#include <chrono>
#include <exception>
#include <iostream>
#include <thread>   // std::this_thread::sleep_for

#include "call.hpp"
#include "nk/bytes.hpp"

void show_every_recv(int fd, std::size_t buffer_size) {
  nk::Bytes buffer(buffer_size);
  std::size_t total = 0;
  for (int number = 1;; ++number) {
    const ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
    if (received < 0) nk::throw_errno("recv");
    std::cout << "recv #" << number << ": " << received << " bytes\n";
    if (received == 0) break;   // the other side has finished: lesson 7
    const auto count = static_cast<std::size_t>(received);
    total += count;
    // Only the first `count` bytes are new. What lies behind them is old.
    if (count <= 32) std::cout << nk::hexdump(nk::ByteView(buffer).first(count));
  }
  std::cout << "total: " << total << " bytes\n";
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: chunks IP PORT [WAIT_MS] [BUFFER_SIZE]\n";
    return 2;
  }
  try {
    const int wait_ms = argc > 3 ? parse_number(argv[3], 0, 60'000) : 0;
    const int buffer_size = argc > 4 ? parse_number(argv[4], 1, 1'000'000) : 4096;
    const nk::UniqueFd fd = call(argv[1], argv[2]);
    std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
    show_every_recv(fd.get(), static_cast<std::size_t>(buffer_size));
  } catch (const std::exception& problem) {
    std::cerr << "chunks: " << problem.what() << "\n";
    return 1;
  }
}
