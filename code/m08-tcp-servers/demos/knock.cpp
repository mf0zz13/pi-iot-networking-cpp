// Connects, says "hi", and measures how long each part takes.
//   knock [host] [port]
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

int main(int argc, char** argv) {
  using Clock = std::chrono::steady_clock;
  const auto ms_since = [](Clock::time_point start) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count();
  };
  try {
    const std::string host = argc > 1 ? argv[1] : "127.0.0.1";
    const auto port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 5050);

    const auto start = Clock::now();
    const nk::UniqueFd fd = nk::tcp_connect(host, port);
    std::cout << "connected after  " << ms_since(start) << " ms" << std::endl;
    nk::send_all(fd.get(), nk::as_bytes("hi\n"));
    std::cout << "sent after       " << ms_since(start) << " ms" << std::endl;

    std::array<std::uint8_t, 64> buffer;
    const std::size_t count = nk::recv_some(fd.get(), buffer);
    std::cout << (count > 0 ? "answered after   " : "hung up on after ") << ms_since(start)
              << " ms\n";
  } catch (const std::exception& problem) {
    std::cerr << "knock: " << problem.what() << "\n";
    return 1;
  }
}
