// Module 08's problem, measured. A silent client connects first, a polite one second.
//   slow_client          one thread serves both, one after the other
//   slow_client threads  every client gets a thread of its own
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

// Sends everything back until the client hangs up. The descriptor belongs to this function.
void echo(nk::UniqueFd client) {
  std::array<std::uint8_t, 512> buffer;
  while (true) {
    const std::size_t count = nk::recv_some(client.get(), buffer);   // a silent client: wait HERE
    if (count == 0) return;
    nk::send_all(client.get(), std::span(buffer).first(count));
  }
}

// Connects, says nothing for three seconds, hangs up.
void silent_client(std::uint16_t port) {
  const nk::UniqueFd server = nk::tcp_connect("127.0.0.1", port);
  std::this_thread::sleep_for(3s);
}

// Comes a little later, says hello and measures how long the answer takes.
void polite_client(std::uint16_t port) {
  std::this_thread::sleep_for(200ms);
  const nk::UniqueFd server = nk::tcp_connect("127.0.0.1", port);
  const auto start = Clock::now();
  nk::send_all(server.get(), nk::as_bytes("hello\n"));
  std::array<std::uint8_t, 64> answer;
  nk::recv_some(server.get(), answer);
  const std::chrono::duration<double, std::milli> waited = Clock::now() - start;
  std::cout << "polite client: answer after " << waited.count() << " ms\n";
}

int main(int argc, char** argv) {
  const bool use_threads = argc > 1 && std::string(argv[1]) == "threads";
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const std::uint16_t port = nk::local_port(listener.get());

  std::jthread silent(silent_client, port);   // starts running at once
  std::jthread polite(polite_client, port);

  std::vector<std::jthread> helpers;
  for (int i = 0; i < 2; ++i) {
    nk::Accepted client = nk::tcp_accept(listener.get());
    if (use_threads) {
      helpers.emplace_back(echo, std::move(client.fd));   // a new thread runs echo()
    } else {
      echo(std::move(client.fd));                         // this thread runs echo()
    }
  }
}   // every jthread's destructor waits here until its thread has finished
