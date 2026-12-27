// A doorbell without a cable: press the button, and everybody on the network hears it.
//   doorbell ring [ADDRESS PORT [TIMES]]    waits for the button, or rings TIMES times by itself
//   doorbell listen [PORT]                  reports every ring; Ctrl-C ends it
//
// One datagram, 12 bytes:  "BELL" (4 bytes) | u32 session | u32 ring number, from 1
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>

#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

const std::string group = "239.255.42.42";
constexpr std::uint16_t bell_port = 7040;

// ---- step 1: the message -----------------------------------------------------------

struct Ring {
  std::uint32_t session;   // chosen anew at every start of the bell
  std::uint32_t number;
};

nk::Bytes encode_ring(const Ring& ring) {
  return nk::ByteWriter().text("BELL").u32(ring.session).u32(ring.number).take();
}

Ring parse_ring(nk::ByteView datagram) {
  nk::ByteReader reader(datagram);
  if (nk::to_text(reader.bytes(4)) != "BELL") throw nk::ParseError("not a bell");
  const std::uint32_t session = reader.u32();
  const std::uint32_t number = reader.u32();
  if (reader.remaining() != 0) throw nk::ParseError("too long");
  return {session, number};
}

// ---- step 2: listening (RingLog is step 6) -----------------------------------------

nk::UniqueFd open_socket() {
  nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  return fd;
}

class RingLog {
 public:
  void received(const Ring& ring) {
    if (!last_ || last_->session != ring.session) {
      std::cout << "a bell has started" << std::endl;
      last_ = Ring{ring.session, 0};
    }
    if (ring.number <= last_->number) return;   // another copy of a ring we know
    const std::uint32_t missed = ring.number - last_->number - 1;
    if (missed > 0) std::cout << "missed " << missed << std::endl;
    std::cout << "ring " << ring.number << std::endl;
    last_ = ring;
  }

 private:
  std::optional<Ring> last_;
};

void listen(std::uint16_t port) {
  const nk::UniqueFd fd = open_socket();
  const nk::SocketAddress all = nk::resolve("0.0.0.0", port, SOCK_DGRAM).front();
  const std::string what = "bind " + all.to_string();
  if (::bind(fd.get(), all.data(), all.length) < 0) nk::throw_errno(what);
  ip_mreq membership{};   // imr_interface stays 0.0.0.0: the kernel chooses
  membership.imr_multiaddr.s_addr = htonl(nk::Ipv4Addr::parse(group).value().value);
  if (::setsockopt(fd.get(), IPPROTO_IP, IP_ADD_MEMBERSHIP, &membership, sizeof membership) < 0) {
    nk::throw_errno("join " + group);
  }
  std::cout << "listening on port " << port << std::endl;

  RingLog log;
  while (true) {
    std::uint8_t buffer[64];
    const ssize_t n = ::recvfrom(fd.get(), buffer, sizeof buffer, 0, nullptr, nullptr);
    if (n < 0) nk::throw_errno("recvfrom");
    try {
      const Ring ring = parse_ring(nk::ByteView(buffer, static_cast<std::size_t>(n)));
      log.received(ring);
    } catch (const nk::ParseError& problem) {
      std::cout << "ignored a datagram: " << problem.what() << std::endl;
    }
  }
}

// ---- step 3: sending (three copies since step 6) -----------------------------------

void send_ring(int fd, const nk::SocketAddress& to, const Ring& ring) {
  const nk::Bytes data = encode_ring(ring);
  const std::string what = "send to " + to.to_string();   // before the call: it may change errno
  for (int copy = 0; copy < 3; ++copy) {
    if (copy > 0) std::this_thread::sleep_for(std::chrono::milliseconds(60));
    if (::sendto(fd, data.data(), data.size(), 0, to.data(), to.length) < 0) nk::throw_errno(what);
  }
}

// ---- step 4: the button ------------------------------------------------------------

void wait_for_press(nk::InputPin& button) {
  while (true) {
    pollfd waiter{button.fd(), POLLIN, 0};
    if (::poll(&waiter, 1, -1) < 0) nk::throw_errno("poll");
    const auto event = button.read_event();
    if (event && event->pressed) return;
  }
}

void ring(const nk::SocketAddress& to, std::uint32_t times) {
  nk::Bench bench = nk::open_bench();
  const nk::UniqueFd fd = open_socket();
  Ring next{std::random_device{}(), 0};
  std::cout << (times > 0 ? "ringing by myself" : "press the button to ring") << std::endl;
  while (times == 0 || next.number < times) {
    if (times == 0) wait_for_press(*bench.button);
    ++next.number;
    bench.yellow->set(true);
    try {
      send_ring(fd.get(), to, next);
      bench.red->set(false);
      std::cout << "sent ring " << next.number << std::endl;
    } catch (const std::system_error& problem) {   // no network right now: keep the bell alive
      bench.red->set(true);
      std::cout << "ring " << next.number << " failed: " << problem.what() << std::endl;
    }
    bench.yellow->set(false);
    if (times > 0) std::this_thread::sleep_for(std::chrono::milliseconds(300));
  }
}

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  try {
    if (mode == "ring" && (argc == 2 || argc == 4 || argc == 5)) {
      const std::string address = argc > 3 ? argv[2] : group;
      const auto port = static_cast<std::uint16_t>(argc > 3 ? std::stoi(argv[3]) : bell_port);
      ring(nk::resolve(address, port, SOCK_DGRAM).front(),
           argc > 4 ? static_cast<std::uint32_t>(std::stoul(argv[4])) : 0);
    } else if (mode == "listen" && argc <= 3) {
      listen(static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : bell_port));
    } else {
      std::cerr << "usage: doorbell ring [ADDRESS PORT [TIMES]] | listen [PORT]\n";
      return 2;
    }
  } catch (const std::exception& problem) {
    std::cerr << "doorbell: " << problem.what() << "\n";
    return 1;
  }
}
