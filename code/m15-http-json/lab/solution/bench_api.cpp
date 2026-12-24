// GIVEN, and finished: it works as soon as your two headers do.
// The breadboard as an API for programs. No password, no encryption: home network only.
//   bench_api [bind-address] [port] [name]        default: 127.0.0.1 8080 sentinel
//   GET /api/status                               all LEDs, the temperature, the name
//   GET /api/leds/red                             one LED: red, yellow or green
//   PUT /api/leds/red     {"on":true}             switch it
#include <sys/epoll.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "nk/bench.hpp"
#include "nk/connection.hpp"
#include "nk/event_loop.hpp"
#include "nk/http.hpp"
#include "nk/json.hpp"
#include "nk/nonblocking.hpp"
#include "nk/signals.hpp"
#include "nk/tcp_server.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

// 32 visitors with a body of 1 MiB each: at most about 32 MiB, which every Pi 4B can spare.
constexpr std::size_t max_visitors = 32;
constexpr auto max_silence = 30s;

nk::HttpResponse json_answer(int status, const nk::JsonObject& body) {
  return {status, {{"Content-Type", "application/json"}}, body.str() + "\n"};
}
nk::HttpResponse problem(int status, const std::string& text) {
  return json_answer(status, nk::JsonObject().add("error", text));
}

class BenchApi {
 public:
  BenchApi(nk::Bench& bench, std::string name) : bench_(bench), name_(std::move(name)) { measure(); }

  // The I2C bus is slow, so requests get the last measurement and never wait for the sensor.
  void measure() {
    try {
      temperature_ = bench_.temperature->read();
    } catch (const std::exception& e) {
      std::cerr << "sensor: " << e.what() << "\n";
    }
  }

  nk::HttpResponse handle(const nk::HttpRequest& request) {
    const std::string leds = "/api/leds/";
    if (request.target == "/api/status") {
      if (request.method != "GET") return wrong_method("GET");
      return json_answer(200, nk::JsonObject()
                                  .add("name", name_)
                                  .add("red", bench_.red->get())
                                  .add("yellow", bench_.yellow->get())
                                  .add("green", bench_.green->get())
                                  .add(temperature_.metric, temperature_.value));
    }
    if (request.target.starts_with(leds)) {
      const std::string colour = request.target.substr(leds.size());
      nk::OutputPin* const led = colour == "red"      ? bench_.red.get()
                                 : colour == "yellow" ? bench_.yellow.get()
                                 : colour == "green"  ? bench_.green.get()
                                                      : nullptr;
      if (led == nullptr) return problem(404, "no led called " + colour);
      const auto state = [&] { return nk::JsonObject().add("led", colour).add("on", led->get()); };
      if (request.method == "GET") return json_answer(200, state());
      if (request.method != "PUT") return wrong_method("GET, PUT");
      try {
        const auto wanted = nk::parse_flat_json(request.body);
        const auto on = wanted.find("on");
        if (on == wanted.end() || (on->second != "true" && on->second != "false")) {
          return problem(400, "say {\"on\":true} or {\"on\":false}");
        }
        led->set(on->second == "true");
      } catch (const nk::ParseError& e) {
        return problem(400, e.what());
      }
      return json_answer(200, state());
    }
    return problem(404, "nothing at " + request.target);
  }

 private:
  static nk::HttpResponse wrong_method(const std::string& allowed) {
    nk::HttpResponse response = problem(405, "use " + allowed);
    response.headers["Allow"] = allowed;
    return response;
  }

  nk::Bench& bench_;
  std::string name_;
  nk::Reading temperature_{"temperature", 0.0, "C", 0};
};

struct Visitor {
  std::shared_ptr<nk::Connection> connection;
  Clock::time_point last_request;
  nk::HttpRequestParser parser{};
};

class ApiServer {
 public:
  ApiServer(nk::EventLoop& loop, nk::UniqueFd listener, BenchApi& api)
      : loop_(loop), listener_(std::move(listener)), api_(api) {
    nk::set_nonblocking(listener_.get());
    loop_.add(listener_.get(), EPOLLIN, [this](std::uint32_t) { welcome(); });
    loop_.add(timer_.fd(), EPOLLIN, [this](std::uint32_t) {
      timer_.acknowledge();
      api_.measure();
      close_silent();
    });
    timer_.arm(1s, 1s);
  }

 private:
  void welcome() {
    try {
      nk::Accepted accepted = nk::tcp_accept(listener_.get());
      if (visitors_.size() >= max_visitors) return;   // full: `accepted` closes itself
      const int fd = accepted.fd.get();
      auto connection = nk::Connection::create(
          loop_, std::move(accepted.fd),
          [this](nk::Connection& c, nk::ByteView data) { receive(c, data); },
          [this](nk::Connection& c) { visitors_.erase(c.fd()); });
      visitors_.emplace(fd, Visitor{std::move(connection), Clock::now()});
    } catch (const std::system_error& problem) {
      if (problem.code().value() != EAGAIN) throw;   // EAGAIN: the visitor left before we looked
    }
  }

  void receive(nk::Connection& connection, nk::ByteView data) {
    Visitor& visitor = visitors_.at(connection.fd());
    try {
      visitor.parser.feed(data);
      while (const auto request = visitor.parser.next()) {   // one packet may hold several
        visitor.last_request = Clock::now();
        nk::HttpResponse response = api_.handle(*request);
        std::cout << request->method << " " << request->target << " " << response.status << std::endl;
        const auto wish = request->headers.find("Connection");
        const bool last = wish != request->headers.end() &&
                          nk::detail::equals_ignore_case(wish->second, "close");
        if (last) response.headers["Connection"] = "close";
        std::string bytes = nk::serialize(response);
        // HEAD: the same headers as for GET, with the true length, but the body stays here.
        if (request->method == "HEAD") bytes.resize(bytes.size() - response.body.size());
        connection.send(nk::as_bytes(bytes));
        if (last) return connection.close_after_flush();   // `visitor` may be gone: touch nothing
        if (!connection.open()) return;
      }
    } catch (const nk::ParseError& e) {
      std::cout << "refused: " << e.what() << std::endl;
      nk::HttpResponse response = problem(400, e.what());
      response.headers["Connection"] = "close";
      connection.send(nk::as_bytes(nk::serialize(response)));
      connection.close_after_flush();
    }
  }

  void close_silent() {
    std::vector<std::shared_ptr<nk::Connection>> late;
    for (const auto& [fd, visitor] : visitors_) {
      if (Clock::now() - visitor.last_request > max_silence) late.push_back(visitor.connection);
    }
    for (const auto& connection : late) connection->close();
  }

  nk::EventLoop& loop_;
  nk::UniqueFd listener_;
  BenchApi& api_;
  nk::TimerFd timer_;
  std::map<int, Visitor> visitors_;
};

// The tests read the line "Listening on ADDRESS:PORT".
int main(int argc, char** argv) {
  try {
    const std::string address = argc > 1 ? argv[1] : "127.0.0.1";
    const auto port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 8080);
    nk::SignalFd signals({SIGINT, SIGTERM});
    nk::Bench bench = nk::open_bench();
    BenchApi api(bench, argc > 3 ? argv[3] : "sentinel");
    nk::EventLoop loop;
    nk::UniqueFd listener = nk::tcp_listen(port, address);
    if (address != "127.0.0.1") {
      std::cerr << "WARNING: no password, no encryption. Home network only.\n";
    }
    std::cout << "Listening on " << address << ":" << nk::local_port(listener.get()) << std::endl;
    ApiServer server(loop, std::move(listener), api);
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      if (signals.read_signal()) loop.stop();
    });
    loop.run();
  } catch (const std::exception& e) {
    std::cerr << "bench_api: " << e.what() << "\n";
    return 1;
  }
}
