// GIVEN, and finished: it works as soon as your nk/mqtt.hpp does.
// The breadboard as an MQTT device, with the topics from lesson 5.
//   mqtt_device HOST PORT DEVICE_ID [CA_FILE]       with CA_FILE: over TLS
// The password comes from the environment variable MQTT_PASSWORD; the user name is DEVICE_ID.
//
// Yellow LED: no broker at the moment. Once we are online, the LEDs belong to the commands.
// Button: report now.
#include <sys/epoll.h>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

#include "nk/backoff.hpp"
#include "nk/bench.hpp"
#include "nk/connect.hpp"
#include "nk/event_loop.hpp"
#include "nk/mqtt.hpp"
#include "nk/signals.hpp"
#include "nk/stream.hpp"
#include "nk/timer.hpp"
#include "nk/tls.hpp"
#include "sentinel_topics.hpp"

using namespace std::chrono_literals;

constexpr auto kAnswerLimit = 5s;      // for the TCP connection, the handshake and each answer
constexpr auto kReportInterval = 5s;

nk::Bytes text(std::string_view s) { return nk::Bytes(s.begin(), s.end()); }

struct Settings {
  std::string host;
  std::uint16_t port;
  std::string device_id, ca_file, password;
};

class Device {
 public:
  Device(nk::EventLoop& loop, nk::Bench& bench, Settings settings)
      : loop_(loop), bench_(bench), settings_(std::move(settings)), topics_(settings_.device_id) {
    // One TLS context for all connections. It also checks at the start that the CA file is good.
    if (!settings_.ca_file.empty()) tls_ = nk::TlsContext::client(settings_.ca_file);
    loop_.add(retry_.fd(), EPOLLIN, [this](std::uint32_t) { retry_.acknowledge(); connect(); });
    loop_.add(report_.fd(), EPOLLIN, [this](std::uint32_t) {
      report_.acknowledge();
      guarded([this] { report(); });
    });
    loop_.add(tick_.fd(), EPOLLIN, [this](std::uint32_t) {
      tick_.acknowledge();
      guarded([this] { mqtt_->tick(); });
    });
    loop_.add(bench_.button->fd(), EPOLLIN, [this](std::uint32_t) {
      while (const auto event = bench_.button->read_event()) {
        if (event->pressed) guarded([this] { report(); });
      }
    });
    retry_.arm(0ms);
  }

  // A planned goodbye. The broker drops the will, so we say "offline" ourselves.
  void stop() {
    guarded([this] {
      mqtt_->publish({topics_.status, text("offline"), 1, true});
      loop_.remove(mqtt_->fd());
      mqtt_->disconnect();
    });
    for (nk::OutputPin* led : {bench_.red.get(), bench_.yellow.get(), bench_.green.get()}) {
      led->set(false);
    }
  }

 private:
  void connect() {
    show_offline();
    std::cout << "connecting to " << settings_.host << ':' << settings_.port << std::endl;
    try {
      mqtt_ = std::make_unique<nk::MqttClient>(open_stream(), options());
      mqtt_->on_message([this](const nk::MqttMessage& message) { obey(message); });
      mqtt_->connect(kAnswerLimit);
      bench_.yellow->set(false);
      // First listen, then say so: "online" means that commands arrive.
      mqtt_->subscribe(topics_.command, 1);
      mqtt_->publish({topics_.status, text("online"), 1, true});
      loop_.add(mqtt_->fd(), EPOLLIN, [this](std::uint32_t) {
        guarded([this] { mqtt_->process_readable(); });
      });
      backoff_.reset();
      std::cout << "online as " << settings_.device_id << std::endl;
      report_.arm(0ms, kReportInterval);
      tick_.arm(1s, 1s);
    } catch (const std::exception& problem) {
      lost(problem.what());
    }
  }

  std::unique_ptr<nk::Stream> open_stream() {
    nk::UniqueFd fd = nk::tcp_connect_timeout(settings_.host, settings_.port, kAnswerLimit);
    nk::set_io_timeout(fd.get(), kAnswerLimit);   // the TLS handshake must not hang either
    if (!tls_) return std::make_unique<nk::TcpStream>(std::move(fd));
    return nk::TlsStream::connect(*tls_, std::move(fd), settings_.host);
  }

  nk::MqttOptions options() const {
    nk::MqttOptions options;
    options.client_id = settings_.device_id;
    if (!settings_.password.empty()) {
      options.username = settings_.device_id;
      options.password = settings_.password;
    }
    options.will = nk::MqttMessage{topics_.status, text("offline"), 1, true};
    return options;
  }

  void obey(const nk::MqttMessage& message) {
    if (message.retain) {
      std::cout << "ignored: a retained command is old news" << std::endl;
      return;
    }
    // A bad command is no reason to give up the connection. Say so and carry on.
    try {
      const std::string done = apply_command(bench_, nk::to_text(message.payload));
      std::cout << "command: " << done << std::endl;
    } catch (const nk::ParseError& problem) {
      std::cout << "ignored: " << problem.what() << std::endl;
    }
  }

  void report() {
    std::string json;
    try {
      json = telemetry_json(bench_.temperature->read());
    } catch (const std::exception& problem) {   // a loose sensor wire is not a network problem
      std::cout << "sensor: " << problem.what() << std::endl;
      return;
    }
    mqtt_->publish({topics_.telemetry, text(json), 1, false});
    std::cout << "sent " << json << std::endl;
  }

  // Runs something that needs the broker. Whatever goes wrong ends this connection.
  template <class Action>
  void guarded(Action action) {
    if (!mqtt_) return;
    try {
      action();
    } catch (const std::exception& problem) {
      lost(problem.what());
    }
  }

  void lost(const std::string& reason) {
    if (mqtt_) loop_.remove(mqtt_->fd());
    mqtt_.reset();
    report_.disarm();
    tick_.disarm();
    show_offline();
    const auto delay = backoff_.next();
    std::cout << reason << "\n  next try in " << delay.count() << " ms" << std::endl;
    retry_.arm(delay);
  }

  // Whoever switched the LEDs on is gone, so what they show is no longer true.
  void show_offline() {
    bench_.red->set(false);
    bench_.yellow->set(true);
    bench_.green->set(false);
  }

  nk::EventLoop& loop_;
  nk::Bench& bench_;
  Settings settings_;
  SentinelTopics topics_;
  std::optional<nk::TlsContext> tls_;
  nk::Backoff backoff_{1s, 60s};
  nk::TimerFd retry_, report_, tick_;
  std::unique_ptr<nk::MqttClient> mqtt_;   // null = not connected
};

int main(int argc, char** argv) {
  if (argc < 4 || argc > 5) {
    std::cerr << "usage: mqtt_device HOST PORT DEVICE_ID [CA_FILE]\n";
    return 2;
  }
  try {
    nk::SignalFd signals({SIGINT, SIGTERM});
    // Not an argument: every user of the Pi can see the arguments of a running program.
    const char* password = std::getenv("MQTT_PASSWORD");
    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    Device device(loop, bench,
                  {argv[1], static_cast<std::uint16_t>(std::stoi(argv[2])), argv[3],
                   argc == 5 ? argv[4] : "", password ? password : ""});
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      if (!signals.read_signal()) return;
      device.stop();
      loop.stop();
    });
    loop.run();
    std::cout << "goodbye" << std::endl;
  } catch (const std::exception& problem) {
    std::cerr << "mqtt_device: " << problem.what() << "\n";
    return 1;
  }
}
