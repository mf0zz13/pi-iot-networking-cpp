// The temperature desk: hands out readings, to one visitor after the other.
//   temp_desk [ADDRESS PORT]       without arguments: 127.0.0.1 5080
// Green LED: free. Yellow: serving. Red: the last visit went wrong. Hold the button to close the desk.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;

struct Place {
  nk::Ipv4Addr ip;
  std::uint16_t port;
};

std::optional<Place> parse_place(std::string_view ip_text, std::string_view port_text) {
  const auto ip = nk::Ipv4Addr::parse(ip_text);
  std::uint16_t port = 0;   // from_chars refuses what does not fit, such as 70000
  const char* const end = port_text.data() + port_text.size();
  const auto [stopped_at, error] = std::from_chars(port_text.data(), end, port);
  if (!ip || error != std::errc{} || stopped_at != end || port == 0) return std::nullopt;
  return Place{*ip, port};
}

nk::UniqueFd open_desk(const Place& place) {
  sockaddr_in mine{};
  mine.sin_family = AF_INET;
  mine.sin_port = htons(place.port);
  mine.sin_addr.s_addr = htonl(place.ip.value);

  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  const int on = 1;
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) != 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  const std::string what = "bind " + place.ip.to_string() + ":" + std::to_string(place.port);
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0) {
    nk::throw_errno(what);
  }
  if (::listen(fd.get(), 64) != 0) nk::throw_errno("listen");
  return fd;
}

void say(int fd, const std::string& text) { nk::send_all(fd, nk::as_bytes(text)); }

// For example: "temperature 21.0 C\n"
std::string reading_text(nk::Bench& bench) {
  const nk::Reading reading = bench.temperature->read();
  std::ostringstream text;
  text << reading.metric << ' ' << std::fixed << std::setprecision(1) << reading.value << ' '
       << reading.unit << '\n';
  return text.str();
}

void serve(int fd, nk::Bench& bench) {
  if (bench.button->pressed()) {
    say(fd, "The desk is closed.\n");
    return;
  }
  nk::set_io_timeout(fd, 10s);
  say(fd, "Press Enter for a reading, Ctrl-C to leave.\n");
  std::array<std::uint8_t, 64> buffer;
  while (nk::recv_some(fd, buffer) > 0) say(fd, reading_text(bench));
}

int main(int argc, char** argv) {
  const auto place = argc == 1   ? parse_place("127.0.0.1", "5080")
                     : argc == 3 ? parse_place(argv[1], argv[2])
                                 : std::nullopt;
  if (!place) {
    std::cerr << "usage: temp_desk [ADDRESS PORT]\n";
    return 2;
  }
  try {
    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd door = open_desk(*place);
    std::cout << "the desk is open at " << place->ip.to_string() << ":" << place->port << std::endl;

    while (true) {
      bench.yellow->set(false);
      bench.green->set(true);
      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;
      const nk::UniqueFd visitor(::accept4(door.get(), reinterpret_cast<sockaddr*>(&peer.storage),
                                           &peer.length, SOCK_CLOEXEC));
      if (!visitor) {
        if (errno == EINTR || errno == ECONNABORTED) continue;   // lesson 7: not the door's fault
        nk::throw_errno("accept");
      }
      bench.green->set(false);
      bench.yellow->set(true);
      std::cout << peer.to_string() << " is here" << std::endl;
      try {
        serve(visitor.get(), bench);
        bench.red->set(false);
        std::cout << peer.to_string() << " has left" << std::endl;
      } catch (const std::exception& problem) {
        bench.red->set(true);
        std::cout << peer.to_string() << " dropped: " << problem.what() << std::endl;
      }
    }
  } catch (const std::exception& problem) {
    std::cerr << "temp_desk: " << problem.what() << "\n";
    return 1;
  }
}
