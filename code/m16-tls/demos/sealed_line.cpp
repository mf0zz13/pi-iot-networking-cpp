// The meddler again, but this time the line is sealed. He sits between the two sockets, passes
// bytes on, and tries his tricks on them.
//   sealed_line CERT_DIR            made with tools/make_test_certs.sh
#include <array>
#include <atomic>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <thread>

#include "nk/stream.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nk/tls.hpp"

enum class Trick { None, FlipOneBit, CutTheLine };

// Copies from one socket to the other. The trick is played on the first bytes that arrive after
// `armed` was set, and only there.
void pass_on(int from, int to, Trick trick, const std::atomic<bool>& armed) {
  std::array<std::uint8_t, 4096> buffer;
  try {
    while (const std::size_t count = nk::recv_some(from, buffer)) {
      if (armed && trick == Trick::CutTheLine) break;
      if (armed && trick == Trick::FlipOneBit) buffer[count / 2] ^= 0x01;
      nk::send_all(to, nk::ByteView(buffer).first(count));
    }
  } catch (const std::exception&) {
    // One of the two has gone. Then there is nothing left to pass on.
  }
  ::shutdown(to, SHUT_WR);
}

// This function does not know whether the stream is encrypted, and need not know.
void desk(nk::Stream& stream) {
  std::array<std::uint8_t, 256> buffer;
  while (const std::size_t count = stream.read_some(buffer)) {
    std::cout << "  desk got \"" << nk::to_text(nk::ByteView(buffer).first(count)) << "\"\n";
  }
  std::cout << "  desk: the client said goodbye\n";
}

void play(const std::string& dir, Trick trick) {
  const nk::UniqueFd desk_door = nk::tcp_listen(0);
  const nk::UniqueFd middle_door = nk::tcp_listen(0);
  nk::UniqueFd client_fd = nk::tcp_connect("127.0.0.1", nk::local_port(middle_door.get()));
  const nk::UniqueFd left = nk::tcp_accept(middle_door.get()).fd;
  const nk::UniqueFd right = nk::tcp_connect("127.0.0.1", nk::local_port(desk_door.get()));
  nk::UniqueFd server_fd = nk::tcp_accept(desk_door.get()).fd;

  std::atomic<bool> armed = false;
  std::jthread forward([&] { pass_on(left.get(), right.get(), trick, armed); });
  std::jthread back([&] { pass_on(right.get(), left.get(), Trick::None, armed); });

  std::jthread server([&] {
    try {
      const auto context = nk::TlsContext::server(dir + "/server.pem", dir + "/server.key");
      const auto stream = nk::TlsStream::accept(context, std::move(server_fd));
      stream->write_all(nk::as_bytes("ready"));
      desk(*stream);
    } catch (const std::exception& problem) {
      std::cout << "  desk: " << problem.what() << "\n";
    }
  });

  const auto context = nk::TlsContext::client(dir + "/ca.pem");
  const auto stream = nk::TlsStream::connect(context, std::move(client_fd), "localhost");
  std::array<std::uint8_t, 16> buffer;
  stream->read_some(buffer);   // "ready": the handshake is over on both sides
  armed = true;
  stream->write_all(nk::as_bytes("red off"));
}   // the client says goodbye here, then everybody goes home

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: sealed_line CERT_DIR\n";
    return 2;
  }
  try {
    std::cout << "The meddler only passes bytes on:\n";
    play(argv[1], Trick::None);
    std::cout << "The meddler flips one bit:\n";
    play(argv[1], Trick::FlipOneBit);
    std::cout << "The meddler cuts the line:\n";
    play(argv[1], Trick::CutTheLine);
  } catch (const std::exception& problem) {
    std::cerr << "sealed_line: " << problem.what() << "\n";
    return 1;
  }
}
