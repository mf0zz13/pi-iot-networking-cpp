// Sends one ping without any privileges, and compares what we wrote with what comes back.
#include <netinet/in.h>
#include <sys/socket.h>

#include <cerrno>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

void show(const std::string& title, nk::ByteView message) {
  std::cout << title << "\n" << nk::hexdump(message);
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: one_ping IPV4-ADDRESS\n";
    return 2;
  }
  try {
    const auto targets = nk::resolve(argv[1], 0, SOCK_DGRAM);
    if (targets.front().family() != AF_INET) {
      std::cerr << "one_ping: IPv4 only\n";
      return 2;
    }

    const nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_ICMP));
    if (!fd) nk::throw_errno("ping socket");
    nk::set_io_timeout(fd.get(), std::chrono::seconds(1));

    // type 8, code 0, checksum 0 (wrong on purpose), id 0x1234, seq 1, data
    const nk::Bytes request =
        nk::ByteWriter().u8(8).u8(0).u16(0).u16(0x1234).u16(1).text("sentinel").take();
    show("we wrote:", request);

    const auto start = std::chrono::steady_clock::now();
    if (::sendto(fd.get(), request.data(), request.size(), 0, targets.front().data(),
                 targets.front().length) < 0) {
      nk::throw_errno("sendto");
    }

    nk::Bytes reply(1500);
    const ssize_t size = ::recv(fd.get(), reply.data(), reply.size(), 0);
    if (size < 0 && errno == EAGAIN) {
      std::cout << "no answer within one second\n";
      return 1;
    }
    if (size < 0) nk::throw_errno("recv");
    const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;

    reply.resize(static_cast<std::size_t>(size));
    show("came back:", reply);
    std::cout << std::fixed << std::setprecision(2) << elapsed.count() << " ms\n";
  } catch (const std::exception& problem) {
    std::cerr << "one_ping: " << problem.what() << "\n";
    return 1;
  }
}
