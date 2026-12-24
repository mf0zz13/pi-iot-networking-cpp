// The breadboard as a web page, and as an API for programs. No password, no encryption: for
// your home network only.
//   pi_page [bind-address] [port]        default: 127.0.0.1 8080
//   GET  /                    the page
//   GET  /api/status          the same facts as JSON
//   POST /leds/red/on         switch an LED (red, yellow, green; on, off)
#include <sys/epoll.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/connection.hpp"
#include "nk/event_loop.hpp"
#include "nk/framing.hpp"
#include "nk/nonblocking.hpp"
#include "nk/signals.hpp"
#include "nk/tcp_server.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr std::size_t max_visitors = 32;
constexpr int max_lines = 64;
constexpr auto max_wait = 10s;

struct Answer {
  std::string status;           // "200 OK"
  std::string type;             // Content-Type
  std::string body;
  std::string extra{};          // more header lines, each with its \r\n
};

struct Visitor {
  std::shared_ptr<nk::Connection> connection;
  nk::LineDecoder lines{};      // from module 09: at most 4096 bytes per line
  std::string request_line{};   // empty until it has arrived
  int line_count = 0;
  Clock::time_point arrived = Clock::now();
};

class PiPage {
 public:
  PiPage(nk::EventLoop& loop, nk::Bench& bench, const std::string& address, std::uint16_t port)
      : loop_(loop), bench_(bench), listener_(nk::tcp_listen(port, address)) {
    nk::set_nonblocking(listener_.get());
    loop_.add(listener_.get(), EPOLLIN, [this](std::uint32_t) { welcome(); });
    loop_.add(timer_.fd(), EPOLLIN, [this](std::uint32_t) {
      timer_.acknowledge();
      every_second();
    });
    measure();
    timer_.arm(1s, 1s);
  }

 private:
  // ---- visitors ------------------------------------------------------------------------------

  void welcome() {
    try {
      nk::Accepted accepted = nk::tcp_accept(listener_.get());
      if (visitors_.size() >= max_visitors) return;   // full: `accepted` closes itself
      const int fd = accepted.fd.get();
      auto connection = nk::Connection::create(
          loop_, std::move(accepted.fd),
          [this](nk::Connection& c, nk::ByteView data) { receive(c, data); },
          [this](nk::Connection& c) { visitors_.erase(c.fd()); });
      visitors_.emplace(fd, Visitor{std::move(connection)});
    } catch (const std::system_error& problem) {
      if (problem.code().value() != EAGAIN) throw;   // EAGAIN: the visitor left before we looked
    }
  }

  void receive(nk::Connection& connection, nk::ByteView data) {
    Visitor& visitor = visitors_.at(connection.fd());
    try {
      visitor.lines.feed(data);
      while (const auto line = visitor.lines.next()) {
        if (++visitor.line_count > max_lines) throw nk::ParseError("too many headers");
        if (visitor.request_line.empty()) {
          visitor.request_line = *line;
        } else if (line->empty()) {
          reply(connection, handle(visitor.request_line));
          return;   // the visitor may be gone by now, so do not touch it again
        }
        // Every other line is a header. This server needs none of them.
      }
    } catch (const nk::ParseError& problem) {
      std::cout << "refused: " << problem.what() << std::endl;
      reply(connection, {"400 Bad Request", "text/plain", "I do not understand that.\n"});
    }
  }

  void reply(nk::Connection& connection, const Answer& answer) {
    connection.send(nk::as_bytes("HTTP/1.1 " + answer.status + "\r\n" +
                                 "Content-Type: " + answer.type + "\r\n" +
                                 "Content-Length: " + std::to_string(answer.body.size()) + "\r\n" +
                                 "Connection: close\r\n" + answer.extra + "\r\n" + answer.body));
    connection.close_after_flush();
  }

  // ---- requests ------------------------------------------------------------------------------

  Answer handle(const std::string& request_line) {
    std::istringstream words(request_line);
    std::string method, target, version, more;
    words >> method >> target >> version;
    if (!version.starts_with("HTTP/1.") || words >> more) throw nk::ParseError("bad request line");
    std::cout << method << " " << target << std::endl;

    if (target == "/" || target == "/api/status") {
      if (method != "GET") return wrong_method("GET");
      if (target == "/") return {"200 OK", "text/html; charset=utf-8", page()};
      return {"200 OK", "application/json", status_json()};
    }
    if (target.starts_with("/leds/")) {
      const std::string rest = target.substr(6);              // "red/on"
      const std::size_t slash = rest.find('/');
      nk::OutputPin* const led = find_led(rest.substr(0, slash));
      const std::string wanted = slash == std::string::npos ? "" : rest.substr(slash + 1);
      if (led != nullptr && (wanted == "on" || wanted == "off")) {
        if (method != "POST") return wrong_method("POST");
        led->set(wanted == "on");
        // "Done. Now look over there": the browser loads the page again.
        return {"303 See Other", "text/plain", "", "Location: /\r\n"};
      }
    }
    return {"404 Not Found", "text/plain", "There is nothing here.\n"};
  }

  static Answer wrong_method(const std::string& allowed) {
    return {"405 Method Not Allowed", "text/plain", "Use " + allowed + ".\n",
            "Allow: " + allowed + "\r\n"};
  }

  nk::OutputPin* find_led(const std::string& colour) {
    if (colour == "red") return bench_.red.get();
    if (colour == "yellow") return bench_.yellow.get();
    if (colour == "green") return bench_.green.get();
    return nullptr;
  }

  std::string temperature_text() const {
    if (!temperature_) return "null";
    std::ostringstream text;
    text << std::fixed << std::setprecision(1) << *temperature_;
    return text.str();
  }

  // All of this text is our own. Text from outside would have to be escaped: see lesson 5.
  std::string status_json() const {
    const auto word = [](bool value) { return value ? "true" : "false"; };
    std::ostringstream json;
    json << "{\"red\":" << word(bench_.red->get()) << ",\"yellow\":" << word(bench_.yellow->get())
         << ",\"green\":" << word(bench_.green->get())
         << ",\"button\":" << word(bench_.button->pressed())
         << ",\"temperature\":" << temperature_text() << "}\n";
    return json.str();
  }

  std::string page() {
    std::string html = R"(<!doctype html>
<html lang="en">
<head>
<title>Sentinel</title>
<meta name="viewport" content="width=device-width">
<meta http-equiv="refresh" content="5">
</head>
<body>
<h1>Sentinel</h1>
)";
    html += "<p>Temperature: " + (temperature_ ? temperature_text() + " &deg;C" : "unknown") + "</p>\n";
    html += std::string("<p>Button: ") + (bench_.button->pressed() ? "pressed" : "up") + "</p>\n";
    for (const std::string colour : {"red", "yellow", "green"}) {
      const bool on = find_led(colour)->get();
      html += "<form method=\"post\" action=\"/leds/" + colour + (on ? "/off" : "/on") + "\">" +
              colour + " is " + (on ? "on" : "off") + " <button>switch " + (on ? "off" : "on") +
              "</button></form>\n";
    }
    return html + "</body>\n</html>\n";
  }

  // ---- once a second -------------------------------------------------------------------------

  void every_second() {
    measure();
    // Collect first, close later: close() erases from the map that we are walking through.
    std::vector<std::shared_ptr<nk::Connection>> late;
    for (const auto& [fd, visitor] : visitors_) {
      if (Clock::now() - visitor.arrived > max_wait) late.push_back(visitor.connection);
    }
    for (const auto& connection : late) connection->close();
  }

  void measure() {
    try {
      temperature_ = bench_.temperature->read().value;
    } catch (const std::exception& problem) {   // a loose wire must not stop the server
      std::cerr << "sensor: " << problem.what() << "\n";
      temperature_.reset();
    }
  }

  nk::EventLoop& loop_;
  nk::Bench& bench_;
  nk::UniqueFd listener_;
  nk::TimerFd timer_;
  std::map<int, Visitor> visitors_;
  std::optional<double> temperature_;
};

int main(int argc, char** argv) {
  try {
    const std::string address = argc > 1 ? argv[1] : "127.0.0.1";
    const auto port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 8080);
    nk::SignalFd signals({SIGINT, SIGTERM});
    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    PiPage server(loop, bench, address, port);
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      if (signals.read_signal()) loop.stop();
    });
    if (address != "127.0.0.1") {
      std::cout << "WARNING: no password, no encryption. Home network only.\n";
    }
    std::cout << "pi_page on http://" << address << ":" << port << "/" << std::endl;
    loop.run();
    std::cout << "bye" << std::endl;
  } catch (const std::exception& problem) {
    std::cerr << "pi_page: " << problem.what() << "\n";
    return 1;
  }
}
