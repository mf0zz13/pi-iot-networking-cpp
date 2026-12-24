// Publishes one message with bytes written out by hand. No MQTT library, not even ours.
//   raw_publish [PORT]        default: 1883, the mosquitto on this Pi
#include <chrono>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

int main(int argc, char** argv) {
  const nk::Bytes connect{
      0x10, 15,                         // CONNECT, 15 more bytes
      0, 4, 'M', 'Q', 'T', 'T',         // the protocol's name, with its length in front
      4,                                // 4 means version 3.1.1
      0x02,                             // flags: start with a clean session
      0, 60,                            // keep-alive: 60 seconds
      0, 3, 'r', 'a', 'w'};             // client id
  const nk::Bytes publish{
      0x30, 13,                         // PUBLISH with QoS 0, 13 more bytes
      0, 6, 'd', 'e', 'm', 'o', '/', 'a',   // topic
      'h', 'e', 'l', 'l', 'o'};         // payload: whatever is left, so it needs no length
  const nk::Bytes disconnect{0xE0, 0};  // nothing to add

  try {
    const auto port = static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 1883);
    const nk::UniqueFd fd = nk::tcp_connect("localhost", port);
    nk::set_io_timeout(fd.get(), std::chrono::seconds(3));

    nk::send_all(fd.get(), connect);
    std::cout << "sent CONNECT\n" << nk::hexdump(connect);

    // The answer, CONNACK, always has 4 bytes. TCP may still deliver them in pieces.
    nk::Bytes answer(4);
    std::size_t have = 0;
    while (have < answer.size()) {
      const std::size_t got = nk::recv_some(fd.get(), std::span(answer).subspan(have));
      if (got == 0) throw std::runtime_error("the broker hung up");
      have += got;
    }
    std::cout << "received\n" << nk::hexdump(answer);
    if (answer[0] != 0x20 || answer[3] != 0) throw std::runtime_error("the broker said no");

    nk::send_all(fd.get(), publish);
    std::cout << "sent PUBLISH\n" << nk::hexdump(publish);
    nk::send_all(fd.get(), disconnect);
  } catch (const std::exception& problem) {
    std::cerr << "raw_publish: " << problem.what() << "\n";
    return 1;
  }
}
