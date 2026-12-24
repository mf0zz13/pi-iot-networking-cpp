// The other end for still_there: answers every Ping frame with a Pong. One visitor at a time.
//   pong_desk [PORT [BIND_ADDRESS]]        default: 5140 on 127.0.0.1
#include <array>
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/framing.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

void serve(int fd) {
  nk::FrameDecoder decoder;
  std::array<std::uint8_t, 1024> buffer;
  while (const std::size_t count = nk::recv_some(fd, buffer)) {
    decoder.feed(nk::ByteView(buffer).first(count));
    while (const auto frame = decoder.next()) {
      if (frame->type != nk::MsgType::Ping) continue;
      nk::send_all(fd, nk::encode_frame({nk::MsgType::Pong, frame->payload}));
      std::cout << "ping answered" << std::endl;
    }
  }
}

int main(int argc, char** argv) {
  const auto port = static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 5140);
  const nk::UniqueFd listener = nk::tcp_listen(port, argc > 2 ? argv[2] : "127.0.0.1");
  std::cout << "waiting on port " << port << std::endl;
  while (true) {
    const nk::Accepted visitor = nk::tcp_accept(listener.get());
    std::cout << "visitor " << visitor.peer.to_string() << std::endl;
    try {
      serve(visitor.fd.get());
      std::cout << "visitor has left" << std::endl;
    } catch (const std::exception& problem) {
      std::cout << "visitor lost: " << problem.what() << std::endl;
    }
  }
}
