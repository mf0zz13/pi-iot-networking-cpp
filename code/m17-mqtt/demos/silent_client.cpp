// A client that promises a sign of life every 2 seconds, keeps the promise for a while, and then
// falls silent. The TCP connection stays perfectly healthy. What does the broker do?
//   silent_client [PORT]        default: 1883
#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <system_error>
#include <thread>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

int main(int argc, char** argv) {
  const nk::Bytes connect{
      0x10, 32,                                       // CONNECT, 32 more bytes
      0, 4, 'M', 'Q', 'T', 'T', 4,
      0x06,                                           // clean session (0x02) + there is a will (0x04)
      0, 2,                                           // keep-alive: 2 seconds
      0, 4, 'd', 'e', 'm', 'o',                       // client id
      0, 6, 'd', 'e', 'm', 'o', '/', 'w',             // will topic
      0, 6, 'I', ' ', 'd', 'i', 'e', 'd'};            // will payload
  const nk::Bytes pingreq{0xC0, 0};

  try {
    const auto port = static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 1883);
    const nk::UniqueFd fd = nk::tcp_connect("localhost", port);
    nk::set_io_timeout(fd.get(), 10s);
    const auto start = Clock::now();
    const auto say = [&](const std::string& what) {
      std::cout << std::fixed << std::setprecision(1) << std::setw(4)
                << std::chrono::duration<double>(Clock::now() - start).count() << " s  " << what
                << std::endl;
    };

    std::array<std::uint8_t, 64> buffer;
    nk::send_all(fd.get(), connect);
    say("CONNECT sent, " + std::to_string(nk::recv_some(fd.get(), buffer)) + " bytes came back");
    for (int i = 0; i < 3; ++i) {
      std::this_thread::sleep_for(1500ms);
      nk::send_all(fd.get(), pingreq);
      say("PINGREQ sent, " + std::to_string(nk::recv_some(fd.get(), buffer)) + " bytes came back");
    }
    say("now we fall silent, and wait");
    if (nk::recv_some(fd.get(), buffer) == 0) say("the broker closed the connection");
  } catch (const std::exception& problem) {
    std::cerr << "silent_client: " << problem.what() << "\n";
    return 1;
  }
}
