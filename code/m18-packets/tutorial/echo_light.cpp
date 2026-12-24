// Blinks the yellow LED each time somebody pings this Pi. The button prints a report.
// Needs CAP_NET_RAW: sudo setcap cap_net_raw+ep ./echo_light
// For your own Pi, on your own network.
#include <arpa/inet.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <sys/epoll.h>
#include <sys/socket.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/event_loop.hpp"
#include "nk/ipv4.hpp"
#include "nk/signals.hpp"
#include "nk/timer.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd open_tap(const std::string& interface) {
  const unsigned index = ::if_nametoindex(interface.c_str());
  if (index == 0) nk::throw_errno("interface '" + interface + "'");
  nk::UniqueFd fd(::socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("packet socket (is the capability set?)");
  sockaddr_ll where{};
  where.sll_family = AF_PACKET;
  where.sll_protocol = htons(ETH_P_IP);   // IPv4 only, and only what comes in (lesson 1)
  where.sll_ifindex = static_cast<int>(index);
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&where), sizeof where) < 0) {
    nk::throw_errno("bind to " + interface);
  }
  return fd;
}

struct Knock {
  nk::Ipv4Addr from;
  std::uint16_t seq;
};

// An echo request, or nullopt for any other healthy packet. ParseError if the frame is damaged.
std::optional<Knock> find_knock(nk::ByteView frame) {
  nk::ByteReader in(frame);
  in.bytes(14);   // Ethernet header: the kernel has already checked that this is IPv4 for us
  const std::size_t header_length = (in.u8() & 0x0F) * std::size_t{4};
  if (header_length < 20) throw nk::ParseError("IPv4 header too short");
  in.bytes(5);    // priority, total length, id
  const std::uint16_t fragment = in.u16();
  in.u8();        // ttl
  if (in.u8() != 1) return std::nullopt;               // not ICMP
  if ((fragment & 0x1FFF) != 0) return std::nullopt;   // a later piece: no ICMP header inside
  in.u16();       // checksum
  const nk::Ipv4Addr from{in.u32()};
  in.u32();       // destination
  in.bytes(header_length - 20);   // options

  if (in.u8() != 8) return std::nullopt;   // not an echo request
  in.bytes(5);    // code, checksum, id
  return Knock{from, in.u16()};
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: echo_light INTERFACE\n";
    return 2;
  }
  try {
    using namespace std::chrono_literals;
    nk::SignalFd signals({SIGINT, SIGTERM});
    const nk::UniqueFd tap = open_tap(argv[1]);
    nk::Bench bench = nk::open_bench();
    nk::TimerFd light_off;
    nk::EventLoop loop;
    nk::Bytes buffer(65536);
    unsigned long frames = 0, knocks = 0, damaged = 0;

    auto report = [&] {
      std::cout << frames << " packets in, " << knocks << " pings, " << damaged << " damaged" << std::endl;
    };

    loop.add(tap.get(), EPOLLIN, [&](std::uint32_t) {
      sockaddr_ll sender{};
      socklen_t length = sizeof sender;
      const ssize_t size = ::recvfrom(tap.get(), buffer.data(), buffer.size(), MSG_DONTWAIT,
                                      reinterpret_cast<sockaddr*>(&sender), &length);
      if (size < 0) {
        if (errno == EAGAIN || errno == EINTR) return;
        nk::throw_errno("receive frame");
      }
      ++frames;
      if (sender.sll_pkttype != PACKET_HOST) return;   // broadcast or multicast: not for us alone
      try {
        const auto knock = find_knock(nk::ByteView(buffer).first(static_cast<std::size_t>(size)));
        if (!knock) return;
        ++knocks;
        std::cout << "ping from " << knock->from.to_string() << ", seq " << knock->seq << std::endl;
        if (!bench.yellow->get()) {   // a light that is already on keeps its old end time
          bench.yellow->set(true);
          light_off.arm(60ms);
        }
      } catch (const nk::ParseError&) {
        ++damaged;   // a stranger's mistake must never stop our program
      }
    });

    loop.add(light_off.fd(), EPOLLIN, [&](std::uint32_t) {
      light_off.acknowledge();
      bench.yellow->set(false);
    });

    loop.add(bench.button->fd(), EPOLLIN, [&](std::uint32_t) {
      while (const auto event = bench.button->read_event()) {
        if (event->pressed) report();
      }
    });

    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      signals.read_signal();
      loop.stop();
    });

    std::cout << "waiting for pings on " << argv[1] << std::endl;
    loop.run();
    bench.yellow->set(false);
    report();
  } catch (const std::exception& problem) {
    std::cerr << "echo_light: " << problem.what() << "\n";
    return 1;
  }
}
