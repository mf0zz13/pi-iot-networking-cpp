// Lab 13 — one lamp, many hands: the button and every TCP client, served by one event loop.
// The rules are in lab.md, "The switchboard". Everything is given except TODO 9.
#pragma once
#include <sys/epoll.h>

#include <cerrno>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/connection.hpp"
#include "nk/event_loop.hpp"
#include "nk/framing.hpp"
#include "nk/tcp_server.hpp"

// At most 100 clients with at most 64 KiB of unsent text each: 6.4 MB in the worst case, which
// even a Pi 4B with 1 GB does not notice.
inline constexpr std::size_t kMaxClients = 100;
inline constexpr std::size_t kMaxBuffered = 64 * 1024;
inline constexpr std::size_t kMaxLine = 128;

class Switchboard {
 public:
  Switchboard(nk::EventLoop& loop, nk::Bench& bench, nk::UniqueFd listener)
      : loop_(loop), bench_(bench), listener_(std::move(listener)) {
    nk::set_nonblocking(listener_.get());
    loop_.add(listener_.get(), EPOLLIN, [this](std::uint32_t) { accept_client(); });
    loop_.add(bench_.button->fd(), EPOLLIN, [this](std::uint32_t) { on_button(); });
  }

  // The handlers above hold `this`, so they must not outlive us.
  ~Switchboard() {
    loop_.remove(bench_.button->fd());
    loop_.remove(listener_.get());
    // close() calls on_close, and that erases from clients_. So walk over a map of our own.
    const std::map<int, Client> leaving = std::exchange(clients_, {});
    for (const auto& [fd, client] : leaving) client.connection->close();
  }

  Switchboard(const Switchboard&) = delete;
  Switchboard& operator=(const Switchboard&) = delete;

  std::size_t clients() const { return clients_.size(); }

 private:
  struct Client {
    std::shared_ptr<nk::Connection> connection;
    nk::LineDecoder lines;
  };

  void accept_client() {
    try {
      nk::Accepted visitor = nk::tcp_accept(listener_.get());
      if (clients_.size() >= kMaxClients) return;   // `visitor` goes out of scope: closed
      const auto connection = nk::Connection::create(
          loop_, std::move(visitor.fd),
          [this](nk::Connection& c, nk::ByteView data) { on_data(c, data); },
          [this](nk::Connection& c) { on_close(c); }, kMaxBuffered);
      clients_.emplace(connection->fd(), Client{connection, nk::LineDecoder(kMaxLine)});
      bench_.green->set(true);
      std::cout << "+ " << visitor.peer.to_string() << ", online: " << clients_.size() << std::endl;
      connection->send(nk::as_bytes(std::string("lamp ") + (bench_.yellow->get() ? "on" : "off") + "\n"));
    } catch (const std::system_error& problem) {
      // The client may be gone again before we get here. Then the queue is empty.
      if (problem.code().value() != EAGAIN) throw;
    }
  }

  void on_data(nk::Connection& connection, nk::ByteView data) {
    nk::LineDecoder& lines = clients_.at(connection.fd()).lines;
    try {
      lines.feed(data);
      // Ask open() first. After "quit" the client may be closed and erased, and `lines` with it.
      while (connection.open()) {
        const auto line = lines.next();
        if (!line) break;
        on_line(connection, *line);
      }
    } catch (const nk::ParseError&) {
      connection.send(nk::as_bytes("ERR line too long\n"));
      connection.close_after_flush();
    }
  }

  void on_line(nk::Connection& connection, const std::string& line) {
    if (line == "on" || line == "off") {
      set_lamp(line == "on", "client " + std::to_string(connection.fd()));
    } else if (line == "who") {
      connection.send(nk::as_bytes("online " + std::to_string(clients_.size()) + "\n"));
    } else if (line == "quit") {
      connection.send(nk::as_bytes("bye\n"));
      connection.close_after_flush();
    } else {
      connection.send(nk::as_bytes("ERR say on, off, who or quit\n"));
    }
  }

  void on_close(nk::Connection& connection) {
    clients_.erase(connection.fd());   // fd() is still valid here
    if (clients_.empty()) bench_.green->set(false);
    std::cout << "- a client left, online: " << clients_.size() << std::endl;
  }

  // The loop calls this when the button's descriptor is readable.
  void on_button() {
    // TODO 9: read every waiting event. For each press (not for a release), switch the lamp to
    //         the opposite of what the yellow LED shows now: set_lamp(..., "button").
    throw std::logic_error("TODO 9: Switchboard::on_button");
  }

  // Switches the yellow LED and tells everybody, the one who asked included.
  void set_lamp(bool on, const std::string& who) {
    bench_.yellow->set(on);
    const std::string news = std::string("lamp ") + (on ? "on" : "off") + " (" + who + ")\n";
    std::cout << news << std::flush;
    // Safe only because send() never calls on_close: nobody erases from the map while we walk.
    for (auto& [fd, client] : clients_) client.connection->send(nk::as_bytes(news));
  }

  nk::EventLoop& loop_;
  nk::Bench& bench_;
  nk::UniqueFd listener_;
  std::map<int, Client> clients_;   // descriptor → client
};
