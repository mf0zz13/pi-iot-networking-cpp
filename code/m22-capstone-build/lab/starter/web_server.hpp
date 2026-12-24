// GIVEN. The HTTP server of module 15, without its LEDs: it takes care of the visitors and leaves the
// answers to a function. Everything here runs in the device's event loop.
#pragma once
#include <sys/epoll.h>

#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/connection.hpp"
#include "nk/event_loop.hpp"
#include "nk/http.hpp"
#include "nk/nonblocking.hpp"
#include "nk/tcp_server.hpp"
#include "nk/timer.hpp"

class WebServer {
 public:
  using Answer = std::function<nk::HttpResponse(const nk::HttpRequest&)>;

  WebServer(nk::EventLoop& loop, const std::string& address, std::uint16_t port, Answer answer)
      : loop_(loop), listener_(nk::tcp_listen(port, address)), answer_(std::move(answer)) {
    nk::set_nonblocking(listener_.get());
    loop_.add(listener_.get(), EPOLLIN, [this](std::uint32_t) { welcome(); });
    loop_.add(broom_.fd(), EPOLLIN, [this](std::uint32_t) {
      broom_.acknowledge();
      close_silent();
    });
  }
  WebServer(const WebServer&) = delete;
  WebServer& operator=(const WebServer&) = delete;

  std::uint16_t port() const { return nk::local_port(listener_.get()); }

 private:
  using Clock = std::chrono::steady_clock;
  static constexpr std::size_t kMaxVisitors = 8;      // a person and a few scripts, not the public
  static constexpr std::chrono::seconds kMaxSilence{10};

  struct Visitor {
    std::shared_ptr<nk::Connection> connection;
    Clock::time_point last_request;
    nk::HttpRequestParser parser{};
  };

  void welcome() {
    try {
      nk::Accepted accepted = nk::tcp_accept(listener_.get());
      if (visitors_.size() >= kMaxVisitors) return;   // full: `accepted` closes itself
      const int fd = accepted.fd.get();
      auto connection = nk::Connection::create(
          loop_, std::move(accepted.fd),
          [this](nk::Connection& c, nk::ByteView data) { receive(c, data); },
          [this](nk::Connection& c) { visitors_.erase(c.fd()); });
      visitors_.emplace(fd, Visitor{std::move(connection), Clock::now()});
      if (visitors_.size() == 1) broom_.arm(std::chrono::seconds(1), std::chrono::seconds(1));
    } catch (const std::system_error&) {
      // The visitor left before we looked, or we are out of descriptors. A status page is never a
      // reason to stop the device.
    }
  }

  void receive(nk::Connection& connection, nk::ByteView data) {
    Visitor& visitor = visitors_.at(connection.fd());
    try {
      visitor.parser.feed(data);
      while (const auto request = visitor.parser.next()) {   // one packet may hold several
        visitor.last_request = Clock::now();
        nk::HttpResponse response = answer_(*request);
        const auto wish = request->headers.find("Connection");
        const bool last = wish != request->headers.end() &&
                          nk::detail::equals_ignore_case(wish->second, "close");
        if (last) response.headers["Connection"] = "close";
        std::string bytes = nk::serialize(response);
        // HEAD: the same headers as for GET, with the true length, but the body stays here.
        if (request->method == "HEAD") bytes.resize(bytes.size() - response.body.size());
        connection.send(nk::as_bytes(bytes));
        if (last) return connection.close_after_flush();     // `visitor` may be gone: touch nothing
        if (!connection.open()) return;
      }
    } catch (const nk::ParseError& problem) {
      const nk::HttpResponse response{
          400, {{"Content-Type", "text/plain"}, {"Connection", "close"}}, std::string(problem.what()) + "\n"};
      connection.send(nk::as_bytes(nk::serialize(response)));
      connection.close_after_flush();
    }
  }

  void close_silent() {
    std::vector<std::shared_ptr<nk::Connection>> late;       // close() changes the map
    for (const auto& [fd, visitor] : visitors_) {
      if (Clock::now() - visitor.last_request > kMaxSilence) late.push_back(visitor.connection);
    }
    for (const auto& connection : late) connection->close();
    if (visitors_.empty()) broom_.disarm();                  // nobody here: let the Pi sleep
  }

  nk::EventLoop& loop_;
  nk::UniqueFd listener_;
  Answer answer_;
  nk::TimerFd broom_;
  std::map<int, Visitor> visitors_;
};
