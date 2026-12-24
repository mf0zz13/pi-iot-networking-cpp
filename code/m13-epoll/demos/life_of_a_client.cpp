// Three short scenes with the finished nk::Connection: who owns it, how it says goodbye,
// and what happens to a client that is too slow while we walk over a list of clients.
#include <sys/socket.h>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <utility>

#include "nk/bytes.hpp"
#include "nk/connection.hpp"
#include "nk/error.hpp"
#include "nk/event_loop.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;

struct Line {
  nk::UniqueFd ours, theirs;   // our end goes into the loop, theirs plays the client
};

Line open_line() {
  int ends[2];
  if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) < 0) nk::throw_errno("socketpair");
  return {nk::UniqueFd(ends[0]), nk::UniqueFd(ends[1])};
}

std::string hear(const Line& line) {
  nk::Bytes buffer(400'000);
  const std::size_t got = nk::recv_some(line.theirs.get(), buffer);
  return got < 100 ? nk::to_text(nk::ByteView(buffer).first(got)) : std::to_string(got) + " bytes";
}

const char* yes_no(bool value) { return value ? "yes" : "no"; }

void tell_end(nk::Connection& c) {
  std::cout << "  on_close: fd still valid: " << yes_no(c.fd() >= 0) << ", open: " << yes_no(c.open()) << "\n";
}

void scene_1_the_loop_owns_it() {
  std::cout << "-- 1: nobody but the loop holds the connection\n";
  nk::EventLoop loop;
  Line line = open_line();
  const auto on_data = [](nk::Connection& c, nk::ByteView data) {
    if (nk::to_text(data) == "quit") return c.close();
    c.send(data);
  };
  // We keep no shared_ptr, only a weak_ptr that looks and does not own.
  const std::weak_ptr<nk::Connection> watcher =
      nk::Connection::create(loop, std::move(line.ours), on_data, tell_end);
  std::cout << "after create: alive: " << yes_no(!watcher.expired()) << "\n";
  nk::send_all(line.theirs.get(), nk::as_bytes("hello"));
  loop.run_once(0ms);
  std::cout << "client hears: " << hear(line) << "\n";
  nk::send_all(line.theirs.get(), nk::as_bytes("quit"));
  loop.run_once(0ms);
  std::cout << "after quit: alive: " << yes_no(!watcher.expired()) << "\n";
}

void scene_2_a_goodbye_that_takes_time() {
  std::cout << "-- 2: close_after_flush with a full buffer\n";
  nk::EventLoop loop;
  Line line = open_line();
  const auto c = nk::Connection::create(loop, std::move(line.ours), nullptr, tell_end);
  c->send(nk::Bytes(300'000));
  c->close_after_flush();
  std::cout << "open: " << yes_no(c->open()) << ", still waiting: " << c->buffered() << "\n";
  std::cout << "client hears: " << hear(line) << "\n";
  loop.run_once(0ms);
  std::cout << "client hears: " << hear(line) << "\n";
}

void scene_3_too_slow() {
  std::cout << "-- 3: news for three clients, and one of them never reads\n";
  nk::EventLoop loop;
  Line lines[3] = {open_line(), open_line(), open_line()};
  std::map<int, std::shared_ptr<nk::Connection>> clients;
  for (Line& line : lines) {
    const auto c = nk::Connection::create(
        loop, std::move(line.ours), nullptr,
        [&clients](nk::Connection& gone) { clients.erase(gone.fd()); }, 1000);   // max_buffered
    clients[c->fd()] = c;
  }
  // Fill the first client's buffers to the brim: the kernel's, and 1000 bytes of ours.
  const auto slow = clients.begin()->second;
  while (slow->buffered() == 0) slow->send(nk::Bytes(1000));
  slow->send(nk::Bytes(1000 - slow->buffered()));
  std::cout << "slow client: waiting " << slow->buffered() << ", open: " << yes_no(slow->open()) << "\n";

  for (auto& [fd, client] : clients) client->send(nk::as_bytes("news\n"));
  std::cout << "after the walk: slow one open: " << yes_no(slow->open()) << ", in the map: " << clients.size() << "\n";
  loop.run_once(0ms);
  std::cout << "one turn later: in the map: " << clients.size() << "\n";
}

int main() {
  try {
    scene_1_the_loop_owns_it();
    scene_2_a_goodbye_that_takes_time();
    scene_3_too_slow();
  } catch (const std::exception& problem) {
    std::cerr << "life_of_a_client: " << problem.what() << "\n";
    return 1;
  }
}
