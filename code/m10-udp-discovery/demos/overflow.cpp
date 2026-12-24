// Real loss, inside one machine: a receiver that is busy while datagrams keep coming.
#include <sys/socket.h>

#include <cerrno>
#include <cstdint>
#include <iostream>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp_server.hpp"   // local_port
#include "nk/unique_fd.hpp"

int main() {
  try {
    const nk::UniqueFd receiver(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    if (!receiver) nk::throw_errno("socket");
    const nk::SocketAddress any_port = nk::resolve("127.0.0.1", 0, SOCK_DGRAM).front();
    if (::bind(receiver.get(), any_port.data(), any_port.length) < 0) nk::throw_errno("bind");
    const nk::SocketAddress to =
        nk::resolve("127.0.0.1", nk::local_port(receiver.get()), SOCK_DGRAM).front();

    const nk::UniqueFd sender(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    if (!sender) nk::throw_errno("socket");
    constexpr std::uint32_t count = 5000;
    int errors = 0;
    for (std::uint32_t number = 0; number < count; ++number) {
      const nk::Bytes data = nk::ByteWriter().u32(number).take();
      if (::sendto(sender.get(), data.data(), data.size(), 0, to.data(), to.length) < 0) ++errors;
    }
    std::cout << "sent " << count << " datagrams, " << errors << " errors\n";

    // Only now does the receiver find time to look.
    std::uint32_t arrived = 0;
    std::uint32_t last = 0;
    while (true) {
      std::uint8_t buffer[4];
      // MSG_DONTWAIT: this one call must not wait. "Nothing there" is then the error EAGAIN.
      const ssize_t n = ::recvfrom(receiver.get(), buffer, sizeof buffer, MSG_DONTWAIT, nullptr, nullptr);
      if (n < 0 && errno == EAGAIN) break;
      if (n < 0) nk::throw_errno("recvfrom");
      last = nk::ByteReader(nk::ByteView(buffer, static_cast<std::size_t>(n))).u32();
      ++arrived;
    }
    std::cout << "received " << arrived << ", the last one is number " << last << "\n";
  } catch (const std::exception& problem) {
    std::cerr << "overflow: " << problem.what() << "\n";
    return 1;
  }
}
