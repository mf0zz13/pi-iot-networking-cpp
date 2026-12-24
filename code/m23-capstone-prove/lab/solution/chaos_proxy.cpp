// GIVEN. The program around ChaosProxy. Orders come from standard input, one per line:
//   delay MS | chop BYTES | corrupt N | stall | refuse | clear      last until changed
//   cut                                                             happens once
//   chaos_proxy PORT SERVER SERVER_PORT [ADDRESS]
//   chaos_proxy 8884 localhost 8883
// A script can give the orders too:  (sleep 60; echo cut; sleep 60) | chaos_proxy ...
#include <sys/epoll.h>
#include <unistd.h>

#include <array>
#include <charconv>
#include <csignal>
#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

#include "chaos_proxy.hpp"
#include "nk/event_loop.hpp"
#include "nk/framing.hpp"
#include "nk/log.hpp"
#include "nk/signals.hpp"

std::uint16_t port_number(const std::string& text) {
  std::uint16_t port = 0;
  const auto [stopped, error] = std::from_chars(text.data(), text.data() + text.size(), port);
  if (error != std::errc{} || stopped != text.data() + text.size()) {
    throw std::invalid_argument("not a port: " + text);
  }
  return port;
}

void obey(ChaosProxy& proxy, const std::string& order) {
  try {
    if (order == "cut") proxy.cut();
    else if (!order.empty()) proxy.set(changed(proxy.faults(), order));
    std::cout << "ok " << order << std::endl;
  } catch (const nk::ParseError& problem) {
    std::cout << "no: " << problem.what() << std::endl;
  }
}

int main(int argc, char** argv) {
  if (argc != 4 && argc != 5) {
    std::cerr << "usage: chaos_proxy PORT SERVER SERVER_PORT [ADDRESS]\n";
    return 2;
  }
  try {
    nk::SignalFd signals({SIGINT, SIGTERM});
    nk::EventLoop loop;
    ChaosProxy proxy(loop, port_number(argv[1]), argv[2], port_number(argv[3]),
                     argc == 5 ? argv[4] : "127.0.0.1");
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      if (signals.read_signal()) loop.stop();
    });

    nk::LineDecoder lines;
    const auto listen_to_orders = [&](std::uint32_t) {
      std::array<std::uint8_t, 256> buffer;
      const ssize_t count = ::read(STDIN_FILENO, buffer.data(), buffer.size());
      if (count <= 0) return loop.remove(STDIN_FILENO);   // no more orders; the proxy goes on
      lines.feed(nk::ByteView(buffer).first(static_cast<std::size_t>(count)));
      while (const auto order = lines.next()) obey(proxy, *order);
    };
    try {
      loop.add(STDIN_FILENO, EPOLLIN, listen_to_orders);
    } catch (const std::system_error&) {
      // A file or /dev/null: epoll cannot wait for those. Then there are no orders.
    }

    std::cout << "proxy on port " << proxy.port() << std::endl;
    loop.run();
    return 0;
  } catch (const std::exception& problem) {
    nk::log(nk::LogLevel::Error, problem.what());
    return 1;
  }
}
