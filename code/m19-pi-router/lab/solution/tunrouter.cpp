// Lab 19 — GIVEN. A router between two TUN interfaces, built on your headers.
//   sudo ./lab_tunrouter            tunL is 10.1.0.0/24, tunR is 10.2.0.0/24
//   sudo ./lab_tunrouter --hide     the same, and everything on the left hides behind 10.2.0.1
// Start it, then in a second window: sudo bash demos/rooms.sh router
// LEDs: green = running, yellow = a packet was forwarded, red = a packet was dropped.
// Simulation: sudo NK_SIM=1 ./lab_tunrouter
#include <unistd.h>

#include <array>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "forward.hpp"
#include "nk/bench.hpp"
#include "nk/event_loop.hpp"
#include "nk/signals.hpp"
#include "nk/timer.hpp"
#include "nk/tun.hpp"
#include "translate.hpp"

using namespace std::chrono_literals;

class TunRouter {
 public:
  TunRouter(nk::EventLoop& loop, nk::Bench& bench, bool hide)
      : loop_(loop), bench_(bench), sides_{{{nk::open_tun("tunL"), *nk::Ipv4Addr::parse("10.1.0.1")},
                                            {nk::open_tun("tunR"), *nk::Ipv4Addr::parse("10.2.0.1")}}} {
    if (hide) translator_.emplace(sides_[kRight].own_address);
    routes_.add(*nk::Cidr::parse("10.1.0.0/24"), kLeft);
    routes_.add(*nk::Cidr::parse("10.2.0.0/24"), kRight);
    for (const int side : {kLeft, kRight})
      loop_.add(sides_[side].tun.fd.get(), EPOLLIN, [this, side](std::uint32_t) { on_packet(side); });
    loop_.add(lamp_timer_.fd(), EPOLLIN, [this](std::uint32_t) {
      lamp_timer_.acknowledge();
      bench_.yellow->set(false);
      bench_.red->set(false);
    });
    bench_.green->set(true);
  }

  ~TunRouter() {
    for (const Side& side : sides_) loop_.remove(side.tun.fd.get());
    loop_.remove(lamp_timer_.fd());
    bench_.green->set(false);
    bench_.yellow->set(false);
    bench_.red->set(false);
  }

 private:
  static constexpr int kLeft = 0, kRight = 1;
  struct Side {
    nk::TunDevice tun;
    nk::Ipv4Addr own_address;   // the router's own address in this network
  };

  void on_packet(int from) {
    nk::Bytes packet(65536);
    const ssize_t got = ::read(sides_[from].tun.fd.get(), packet.data(), packet.size());
    if (got < 0) nk::throw_errno("read " + sides_[from].tun.name);   // also when its room was deleted
    packet.resize(static_cast<std::size_t>(got));
    if (packet.empty() || packet[0] >> 4 != 4) return;   // the kernel's own IPv6 chatter

    const std::string arrived = describe(packet);
    // The kernel does it in the same order: translate on arrival, decide, translate on leaving.
    if (translator_ && from == kRight && !translate([&] { return translator_->inbound(packet); }))
      return drop(from, arrived, "nobody asked for it");

    const Decision decision = decide(routes_, packet);
    switch (decision.verdict) {
      case Verdict::Damaged: return drop(from, arrived, "damaged");
      case Verdict::NoRoute: return refuse(from, arrived, "no route", packet, 3);
      case Verdict::Expired: return refuse(from, arrived, "time to live is used up", packet, 11);
      case Verdict::Forward: break;
    }
    if (translator_ && from == kLeft && decision.port == kRight &&
        !translate([&] { return translator_->outbound(packet); }))
      return drop(from, arrived, "cannot be translated");
    const std::string& out = sides_[decision.port].tun.name;
    if (!send(decision.port, packet)) return drop(from, arrived, out + " is down");
    std::cout << sides_[from].tun.name << " > " << out << "  " << describe(packet) << std::endl;
    light(*bench_.yellow, 40ms);
  }

  // A packet may be cut short, and a table may be full. Both cost this one packet, not the router.
  template <class Action> static bool translate(Action action) {
    try { return action(); }
    catch (const std::runtime_error&) { return false; }
  }

  void drop(int from, const std::string& packet, const std::string& why) {
    std::cout << sides_[from].tun.name << " dropped, " << why << ": " << packet << std::endl;
    light(*bench_.red, 400ms);
  }

  // Drops the packet and tells its sender with an ICMP message.
  void refuse(int from, const std::string& text, const std::string& why, const nk::Bytes& packet,
              std::uint8_t icmp_type) {
    drop(from, text, why);
    const nk::Bytes letter = icmp_error(icmp_type, packet, sides_[from].own_address);
    if (!letter.empty()) send(from, letter);
  }

  // False while the interface is switched off: that is a cable that is not plugged in.
  bool send(int port, const nk::Bytes& packet) {
    if (::write(sides_[port].tun.fd.get(), packet.data(), packet.size()) >= 0) return true;
    if (errno == EIO) return false;
    nk::throw_errno("write " + sides_[port].tun.name);
  }

  static std::string describe(const nk::Bytes& packet) {
    try {
      const nk::Bytes frame = nk::ByteWriter().bytes(nk::Bytes(12)).u16(0x0800).bytes(packet).take();
      return "ttl " + std::to_string(packet.at(8)) + " " + nk::describe_frame(frame);
    } catch (const std::exception&) {
      return "unreadable packet";
    }
  }

  void light(nk::OutputPin& lamp, std::chrono::milliseconds time) {
    lamp.set(true);
    lamp_timer_.arm(time);
  }

  nk::EventLoop& loop_;
  nk::Bench& bench_;
  std::array<Side, 2> sides_;
  nk::RoutingTable routes_;
  std::optional<Translator> translator_;
  nk::TimerFd lamp_timer_;
};

int main(int argc, char** argv) {
  const bool hide = argc == 2 && std::string_view(argv[1]) == "--hide";
  if (argc > 2 || (argc == 2 && !hide)) {
    std::cerr << "usage: sudo lab_tunrouter [--hide]\n";
    return 2;
  }
  try {
    nk::SignalFd signals{SIGINT, SIGTERM};
    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    TunRouter router(loop, bench, hide);
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) { signals.read_signal(); loop.stop(); });
    std::cout << "tunL and tunR are ready. Now: sudo bash demos/rooms.sh router" << std::endl;
    loop.run();
    std::cout << "router stopped" << std::endl;
  } catch (const std::exception& problem) {
    std::cerr << "tunrouter: " << problem.what() << "\n";
    return 1;
  }
}
