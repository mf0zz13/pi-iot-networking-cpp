// A network cable made of C++. Its two ends are the interfaces tunL and tunR; every packet that
// goes into one end comes out of the other. The button unplugs it and plugs it in again.
//   sudo ./softwire          then, in a second window: sudo bash rooms.sh wire
// Simulation: sudo NK_SIM=1 ./softwire     Enter presses the button.
#include <fcntl.h>
#include <linux/if_tun.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/event_loop.hpp"
#include "nk/packet.hpp"
#include "nk/signals.hpp"
#include "nk/timer.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd open_end(const char* name) {
  nk::UniqueFd fd(::open("/dev/net/tun", O_RDWR | O_CLOEXEC));
  if (!fd) nk::throw_errno("open /dev/net/tun");
  ifreq request{};
  std::strcpy(request.ifr_name, name);   // ours are short: 15 characters is the limit
  request.ifr_flags = IFF_TUN | IFF_NO_PI;
  if (::ioctl(fd.get(), TUNSETIFF, &request) < 0) nk::throw_errno(std::string("create ") + name);
  return fd;
}

std::string describe(const nk::Bytes& packet) {
  try {
    nk::ByteReader in(packet);
    const auto ip = nk::Ipv4Header::parse(in);
    return ip.src.to_string() + " > " + ip.dst.to_string() + " protocol " +
           std::to_string(ip.protocol) + " ttl " + std::to_string(ip.ttl) + ", " +
           std::to_string(packet.size()) + " bytes";
  } catch (const nk::ParseError&) {
    return "";   // not IPv4: carried like everything else, but not worth a line
  }
}

class SoftWire {
 public:
  SoftWire(nk::EventLoop& loop, nk::Bench& bench)
      : loop_(loop), bench_(bench), left_(open_end("tunL")), right_(open_end("tunR")) {
    loop_.add(left_.get(), EPOLLIN, [this](std::uint32_t) { carry(left_.get(), right_.get()); });
    loop_.add(right_.get(), EPOLLIN, [this](std::uint32_t) { carry(right_.get(), left_.get()); });
    loop_.add(blink_.fd(), EPOLLIN, [this](std::uint32_t) {
      blink_.acknowledge();
      bench_.yellow->set(false);
    });
    loop_.add(bench_.button->fd(), EPOLLIN, [this](std::uint32_t) { on_button(); });
    show_plug();
  }

  ~SoftWire() {
    for (const int fd : {left_.get(), right_.get(), blink_.fd(), bench_.button->fd()}) loop_.remove(fd);
    bench_.green->set(false);
    bench_.yellow->set(false);
    bench_.red->set(false);
  }

 private:
  void carry(int from, int to) {
    nk::Bytes packet(65536);
    const ssize_t got = ::read(from, packet.data(), packet.size());   // always: an unread packet
    if (got < 0) nk::throw_errno("read");                             // would wake us for ever
    packet.resize(static_cast<std::size_t>(got));

    const std::string text = describe(packet);
    if (!plugged_) {
      if (!text.empty()) std::cout << "lost    " << text << std::endl;
      return;
    }
    // EIO: the other end is not switched on yet. A real cable would lose the packet, too.
    if (::write(to, packet.data(), packet.size()) < 0 && errno != EIO) nk::throw_errno("write");
    if (text.empty()) return;
    std::cout << "carried " << text << std::endl;
    bench_.yellow->set(true);
    blink_.arm(std::chrono::milliseconds(40));
  }

  void on_button() {
    while (const auto event = bench_.button->read_event()) {
      if (!event->pressed) continue;
      plugged_ = !plugged_;
      show_plug();
    }
  }

  void show_plug() {
    bench_.green->set(plugged_);
    bench_.red->set(!plugged_);
    std::cout << (plugged_ ? "plugged in" : "unplugged") << std::endl;
  }

  nk::EventLoop& loop_;
  nk::Bench& bench_;
  nk::UniqueFd left_, right_;
  nk::TimerFd blink_;
  bool plugged_ = true;
};

// Without a real button, Enter presses the simulated one.
void add_keyboard(nk::EventLoop& loop, nk::Bench& bench) {
  try {
    loop.add(0, EPOLLIN, [&](std::uint32_t) {
      char text[64];
      if (::read(0, text, sizeof text) <= 0) return loop.remove(0);
      auto& button = static_cast<nk::FakeInput&>(*bench.button);
      button.press();
      button.release();
    });
  } catch (const std::system_error&) {   // standard input is a file or /dev/null
  }
}

int main() {
  try {
    nk::SignalFd signals{SIGINT, SIGTERM};
    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) { signals.read_signal(); loop.stop(); });
    if (bench.simulated) add_keyboard(loop, bench);
    SoftWire wire(loop, bench);
    loop.run();
  } catch (const std::exception& problem) {
    std::cerr << "softwire: " << problem.what() << "\n";
    return 1;
  }
}
