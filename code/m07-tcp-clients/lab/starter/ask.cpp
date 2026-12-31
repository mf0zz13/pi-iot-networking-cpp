// Asks another machine something over TCP, using YOUR nk/tcp.hpp.
//   lab_ask HOST PORT [TEXT]
// Connects, sends TEXT and a newline (if given), then prints whatever arrives until the other
// side finishes or nothing has come for 10 seconds. The LEDs show what is going on:
// yellow = connecting or waiting, green = data has arrived, red = something went wrong.
//
// Nothing to do in this file: it is finished, and works as soon as your headers do.
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <string_view>
#include <thread>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

// The whole text must be a port. 0 means that it is none, as in "9000x" or "70000".
std::uint16_t parse_port(std::string_view text) {
  std::uint16_t port = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, port);
  return error == std::errc{} && stopped_at == end ? port : 0;
}

// A stranger's bytes can hold commands for your terminal, such as "clear the screen". So only
// plain characters are shown, and a dot for every other byte, as in a hexdump.
std::string harmless(nk::ByteView bytes) {
  std::string text;
  for (const std::uint8_t byte : bytes) {
    if (byte == '\r') continue;   // web servers end their lines with \r\n
    const bool plain = (byte >= 0x20 && byte < 0x7f) || byte == '\n' || byte == '\t';
    text += plain ? static_cast<char>(byte) : '.';
  }
  return text;
}

void ask(nk::Bench& bench, const std::string& host, std::uint16_t port, const std::string& text) {
  bench.yellow->set(true);
  const nk::UniqueFd fd = nk::tcp_connect(host, port);
  nk::set_io_timeout(fd.get(), std::chrono::seconds(10));
  std::cerr << "connected to " << host << "\n";
  if (!text.empty()) nk::send_all(fd.get(), nk::as_bytes(text + "\n"));

  std::array<std::uint8_t, 1024> buffer;
  while (const std::size_t count = nk::recv_some(fd.get(), buffer)) {
    bench.yellow->set(false);
    bench.green->set(true);
    std::cout << harmless(nk::ByteView(buffer).first(count)) << std::flush;
  }
  std::cerr << "the other side has finished\n";
}

int main(int argc, char** argv) {
  const std::uint16_t port = argc >= 3 ? parse_port(argv[2]) : 0;
  if (argc < 3 || argc > 4 || port == 0) {
    std::cerr << "usage: lab_ask HOST PORT [TEXT]\n";
    return 2;
  }
  try {
    nk::Bench bench = nk::open_bench();
    int exit_code = 0;
    try {
      ask(bench, argv[1], port, argc == 4 ? argv[3] : "");
    } catch (const std::exception& problem) {
      bench.green->set(false);
      bench.red->set(true);
      std::cerr << problem.what() << "\n";
      exit_code = 1;
    }
    bench.yellow->set(false);
    std::this_thread::sleep_for(std::chrono::seconds(2));   // time to look at the LEDs
    bench.green->set(false);   // the class does not do that for us (module 03)
    bench.red->set(false);
    return exit_code;
  } catch (const std::exception& problem) {
    std::cerr << "breadboard: " << problem.what() << "\n";
    return 1;
  }
}
