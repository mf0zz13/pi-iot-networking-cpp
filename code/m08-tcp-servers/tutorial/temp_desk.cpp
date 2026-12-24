// The temperature desk: a server that hands out readings, one visitor at a time.
//   temp_desk [bind-address] [port]
// Green LED: free. Yellow: serving. Red: the last visit went wrong.
// Hold the button to close the desk.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>

#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;

nk::UniqueFd open_desk(const std::string& bind_address, std::uint16_t port) {
  nk::UniqueFd listener(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!listener) nk::throw_errno("socket");
  const int on = 1;
  if (::setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  if (::inet_pton(AF_INET, bind_address.c_str(), &address.sin_addr) != 1) {
    throw std::invalid_argument(bind_address + " is not an IPv4 address");
  }
  if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) {
    nk::throw_errno("bind " + bind_address);
  }
  if (::listen(listener.get(), 8) < 0) nk::throw_errno("listen");
  return listener;
}

void say(int fd, const std::string& text) { nk::send_all(fd, nk::as_bytes(text)); }

std::string reading_text(nk::Bench& bench) {
  const nk::Reading reading = bench.temperature->read();
  std::ostringstream text;
  text << reading.metric << ' ' << std::fixed << std::setprecision(1) << reading.value << ' '
       << reading.unit << '\n';
  return text.str();
}

void serve_visitor(int fd, nk::Bench& bench) {
  if (bench.button->pressed()) {
    say(fd, "The desk is closed.\n");
    return;
  }
  nk::set_io_timeout(fd, 10s);
  say(fd, "Temperature desk. Press Enter for a reading, Ctrl-C to leave.\n");
  std::array<std::uint8_t, 64> buffer;
  while (nk::recv_some(fd, buffer) > 0) say(fd, reading_text(bench));
}

int main(int argc, char** argv) {
  try {
    const std::string bind_address = argc > 1 ? argv[1] : "127.0.0.1";
    const auto port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 5080);
    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd listener = open_desk(bind_address, port);
    std::cout << "desk open on " << bind_address << ":" << port << std::endl;

    while (true) {
      bench.yellow->set(false);
      bench.green->set(true);
      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;
      const nk::UniqueFd visitor(::accept4(listener.get(),
                                           reinterpret_cast<sockaddr*>(&peer.storage),
                                           &peer.length, SOCK_CLOEXEC));
      if (!visitor) nk::throw_errno("accept");
      bench.green->set(false);
      bench.yellow->set(true);
      std::cout << peer.to_string() << " arrived" << std::endl;
      try {
        serve_visitor(visitor.get(), bench);
        bench.red->set(false);
        std::cout << peer.to_string() << " left" << std::endl;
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
