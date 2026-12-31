// Connects, says "hi", and measures how long each part takes.
//   knock HOST PORT            for example: knock 127.0.0.1 5050
#include <array>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>

#include "door.hpp"   // for parse_number
#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: knock HOST PORT\n";
    return 2;
  }
  using Clock = std::chrono::steady_clock;
  const auto ms_since = [](Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
  };
  try {
    const auto port = static_cast<std::uint16_t>(parse_number(argv[2], 1, 65535));
    const auto start = Clock::now();
    const nk::UniqueFd fd = nk::tcp_connect(argv[1], port);
    std::cout << "connected after " << ms_since(start) << " ms" << std::endl;
    nk::send_all(fd.get(), nk::as_bytes("hi\n"));
    std::cout << "sent after " << ms_since(start) << " ms" << std::endl;

    std::array<std::uint8_t, 64> buffer;
    const std::size_t count = nk::recv_some(fd.get(), buffer);
    std::cout << (count > 0 ? "answered after " : "hung up on after ") << ms_since(start) << " ms\n";
  } catch (const std::exception& problem) {
    std::cerr << "knock: " << problem.what() << "\n";
    return 1;
  }
}
