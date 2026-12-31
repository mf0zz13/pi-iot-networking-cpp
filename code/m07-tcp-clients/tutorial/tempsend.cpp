// Sends the temperature to a listening laptop over TCP, and shows the state on the LEDs.
//   tempsend IP PORT           first, on the laptop: nc -l 9000
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>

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
#include <thread>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;

struct Target {
  nk::Ipv4Addr ip;
  std::uint16_t port;
};

std::optional<Target> parse_target(std::string_view ip_text, std::string_view port_text) {
  const auto ip = nk::Ipv4Addr::parse(ip_text);
  std::uint16_t port = 0;   // from_chars refuses what does not fit, such as 70000
  const char* const end = port_text.data() + port_text.size();
  const auto [stopped_at, error] = std::from_chars(port_text.data(), end, port);
  if (!ip || error != std::errc{} || stopped_at != end || port == 0) return std::nullopt;
  return Target{*ip, port};
}

void show(nk::Bench& bench, bool red, bool yellow, bool green) {
  bench.red->set(red);
  bench.yellow->set(yellow);
  bench.green->set(green);
}

nk::UniqueFd call(const Target& target) {
  sockaddr_in peer{};
  peer.sin_family = AF_INET;
  peer.sin_port = htons(target.port);
  peer.sin_addr.s_addr = htonl(target.ip.value);

  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  const std::string what = "connect to " + target.ip.to_string();
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) != 0) {
    nk::throw_errno(what);
  }
  return fd;
}

// For example: "n=1 up=0s temperature=21.4C button=up\n"
std::string make_line(nk::Bench& bench, int number, std::chrono::seconds uptime) {
  const nk::Reading reading = bench.temperature->read();
  std::ostringstream line;
  line << "n=" << number << " up=" << uptime.count() << "s " << reading.metric << "=" << std::fixed
       << std::setprecision(1) << reading.value << reading.unit
       << " button=" << (bench.button->pressed() ? "down" : "up") << "\n";
  return line.str();
}

void send_text(int fd, std::string_view rest) {
  while (!rest.empty()) {
    const ssize_t sent = ::send(fd, rest.data(), rest.size(), MSG_NOSIGNAL);
    if (sent < 0) {
      if (errno == EINTR) continue;
      nk::throw_errno("send");
    }
    rest.remove_prefix(static_cast<std::size_t>(sent));
  }
}

void limit_waiting(int fd, std::chrono::seconds limit) {
  timeval tv{};
  tv.tv_sec = limit.count();
  if (::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv) != 0) nk::throw_errno("SO_RCVTIMEO");
}

// Waits until something arrives, or until the socket's time limit is over.
// Returns false when the laptop has finished.
bool wait_for_reply(int fd) {
  nk::Bytes buffer(256);
  ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
  while (received < 0 && errno == EINTR) {   // only a knock at the door: go on waiting
    received = ::recv(fd, buffer.data(), buffer.size(), 0);
  }
  if (received == 0) return false;
  if (received > 0) {
    const auto count = static_cast<std::size_t>(received);
    std::cout << "got " << count << " bytes:\n" << nk::hexdump(nk::ByteView(buffer).first(count));
    return true;
  }
  if (errno == EAGAIN) return true;   // silence is fine: nobody has to answer
  nk::throw_errno("recv");
}

void run(nk::Bench& bench, const Target& target) {
  show(bench, false, true, false);
  const nk::UniqueFd fd = call(target);
  limit_waiting(fd.get(), 2s);
  show(bench, false, false, true);
  std::cout << "connected" << std::endl;

  const auto start = std::chrono::steady_clock::now();
  for (int number = 1;; ++number) {
    const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - start);
    const std::string line = make_line(bench, number, uptime);
    send_text(fd.get(), line);
    std::cout << "sent: " << line << std::flush;
    if (!wait_for_reply(fd.get())) break;
  }
  std::cout << "the laptop hung up" << std::endl;
}

int main(int argc, char** argv) {
  const auto target = argc == 3 ? parse_target(argv[1], argv[2]) : std::nullopt;
  if (!target) {
    std::cerr << "usage: tempsend IP PORT\n";
    return 2;
  }
  try {
    nk::Bench bench = nk::open_bench();
    int exit_code = 0;
    try {
      run(bench, *target);
    } catch (const std::exception& problem) {
      std::cerr << "tempsend: " << problem.what() << "\n";
      show(bench, true, false, false);
      std::this_thread::sleep_for(3s);   // time to look at the red LED
      exit_code = 1;
    }
    show(bench, false, false, false);
    return exit_code;
  } catch (const std::exception& problem) {
    std::cerr << "breadboard: " << problem.what() << "\n";
    return 1;
  }
}
