// Asks another machine something over TCP, using YOUR nk/tcp.hpp.
//   lab_ask HOST PORT [TEXT]
// Connects, sends TEXT and a newline (if given), then prints whatever arrives until the other
// side finishes or nothing has come for 10 seconds. The LEDs show what is going on:
// yellow = connecting or waiting, green = data has arrived, red = something went wrong.
//
// Nothing to do in this file: it is finished, and works as soon as your headers do.
#include <array>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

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
    std::cout << nk::to_text(nk::ByteView(buffer).first(count)) << std::flush;
  }
  std::cerr << "the other side has finished\n";
}

int main(int argc, char** argv) {
  int port = 0;
  try {
    if (argc >= 3) port = std::stoi(argv[2]);
  } catch (const std::exception&) {   // not a number: port stays 0
  }
  if (argc < 3 || argc > 4 || port < 1 || port > 65535) {
    std::cerr << "usage: lab_ask HOST PORT [TEXT]\n";
    return 2;
  }
  try {
    nk::Bench bench = nk::open_bench();
    int exit_code = 0;
    try {
      ask(bench, argv[1], static_cast<std::uint16_t>(port), argc == 4 ? argv[3] : "");
    } catch (const std::exception& problem) {
      bench.green->set(false);
      bench.red->set(true);
      std::cerr << problem.what() << "\n";
      exit_code = 1;
    }
    bench.yellow->set(false);
    std::this_thread::sleep_for(std::chrono::seconds(2));   // time to look at the LEDs
    return exit_code;
  } catch (const std::exception& problem) {
    std::cerr << "breadboard: " << problem.what() << "\n";
    return 1;
  }
}
