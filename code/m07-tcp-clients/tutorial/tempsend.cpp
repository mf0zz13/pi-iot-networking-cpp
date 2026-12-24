// Sends the temperature to a listening laptop over TCP, and shows the state on the LEDs.
//   tempsend IP PORT           first, on the laptop: nc -l 5000
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <thread>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

struct Target {
  nk::Ipv4Addr ip;
  std::uint16_t port;
};

std::optional<Target> parse_target(int argc, char** argv) {
  if (argc != 3) return std::nullopt;
  const auto ip = nk::Ipv4Addr::parse(argv[1]);
  const int port = std::atoi(argv[2]);  // gives 0 if the text is not a number
  if (!ip || port < 1 || port > 65535) return std::nullopt;
  return Target{*ip, static_cast<std::uint16_t>(port)};
}

nk::UniqueFd call(const Target& target) {
  sockaddr_in peer{};
  peer.sin_family = AF_INET;
  peer.sin_port = htons(target.port);
  peer.sin_addr.s_addr = htonl(target.ip.value);

  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) != 0) {
    nk::throw_errno("connect to " + target.ip.to_string());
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

void send_text(int fd, const std::string& text) {
  std::size_t done = 0;  // how many bytes the kernel has accepted so far
  while (done < text.size()) {
    const ssize_t sent = ::send(fd, text.data() + done, text.size() - done, MSG_NOSIGNAL);
    if (sent < 0) {
      if (errno == EINTR) continue;
      nk::throw_errno("send");
    }
    done += static_cast<std::size_t>(sent);
  }
}

// Waits until something arrives or the socket's time limit is over.
// Returns false when the laptop has ended the conversation.
bool wait_for_reply(int fd) {
  nk::Bytes buffer(256);
  const ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
  if (received == 0) return false;
  if (received > 0) {
    const auto count = static_cast<std::size_t>(received);
    std::cout << "got " << count << " bytes:\n" << nk::hexdump(nk::ByteView(buffer).first(count));
    return true;
  }
  if (errno == EAGAIN || errno == EINTR) return true;  // silence is fine: nobody has to answer
  nk::throw_errno("recv");
}

void run(nk::Bench& bench, const Target& target) {
  using Clock = std::chrono::steady_clock;
  const auto start = Clock::now();

  bench.yellow->set(true);
  const nk::UniqueFd fd = call(target);
  bench.yellow->set(false);
  bench.green->set(true);
  std::cout << "connected" << std::endl;

  const timeval two_seconds{2, 0};
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_RCVTIMEO, &two_seconds, sizeof two_seconds) != 0) {
    nk::throw_errno("setsockopt");
  }

  for (int number = 1;; ++number) {
    const auto uptime = std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - start);
    const std::string line = make_line(bench, number, uptime);
    send_text(fd.get(), line);
    std::cout << "sent: " << line << std::flush;
    if (!wait_for_reply(fd.get())) break;
  }
  bench.green->set(false);
  std::cout << "the laptop hung up\n";
}

int run_and_show_errors(nk::Bench& bench, const Target& target) {
  try {
    run(bench, target);
    return 0;
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    bench.yellow->set(false);
    bench.green->set(false);
    bench.red->set(true);
    std::this_thread::sleep_for(std::chrono::seconds(3));  // time to see the red LED
    return 1;
  }
}

int main(int argc, char** argv) {
  const auto target = parse_target(argc, argv);
  if (!target) {
    std::cerr << "usage: tempsend IP PORT\n";
    return 2;
  }
  try {
    nk::Bench bench = nk::open_bench();
    return run_and_show_errors(bench, *target);
  } catch (const std::exception& problem) {
    std::cerr << "breadboard: " << problem.what() << "\n";
    return 1;
  }
}
