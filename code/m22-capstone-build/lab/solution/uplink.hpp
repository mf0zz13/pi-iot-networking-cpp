// The connection to the broker: opens it, watches it, and reports when it is gone. When to try again
// is not decided here; that is the job of the state machine in device.hpp.
#pragma once
#include <sys/epoll.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "nk/connect.hpp"
#include "nk/event_loop.hpp"
#include "nk/mqtt.hpp"
#include "nk/stream.hpp"
#include "nk/tcp.hpp"
#include "nk/timer.hpp"
#include "nk/tls.hpp"
#include "sentinel_topics.hpp"
#include "settings.hpp"

class Uplink {
 public:
  // The loop stands still while we connect, so this limit decides how long the button, the status
  // page and the watchdog may have to wait. See the time budget in lesson 2.
  static constexpr std::chrono::milliseconds kAttemptLimit{5000};
  static constexpr std::chrono::milliseconds kAtLeast{1000};     // for each step of an attempt

  struct Handlers {
    std::function<void(std::uint16_t id)> acknowledged;
    std::function<void(const nk::MqttMessage&)> command;
    std::function<void(const std::string& reason)> lost;   // comes from the loop, never from publish()
  };

  Uplink(nk::EventLoop& loop, const Settings& settings, Handlers handlers)
      : loop_(loop), settings_(settings), topics_(settings.device_id), handlers_(std::move(handlers)) {
    // One TLS context for all connections. A bad CA file shows up here, at the start.
    if (settings_.tls) tls_ = nk::TlsContext::client(settings_.ca_file);
    loop_.add(tick_.fd(), EPOLLIN, [this](std::uint32_t) {
      tick_.acknowledge();
      guarded([this] { client_->tick(); });
    });
    loop_.add(report_loss_.fd(), EPOLLIN, [this](std::uint32_t) {
      report_loss_.acknowledge();
      hang_up();
      handlers_.lost(reason_);
    });
  }
  Uplink(const Uplink&) = delete;              // the handlers above point at this object
  Uplink& operator=(const Uplink&) = delete;

  // Returns when the broker has accepted us and our subscription, and "online" is on its way. Nobody
  // waits for the PUBACK of "online": it comes in through the loop, like the one of a reading.
  // Throws if any step fails or takes too long.
  void connect() {
    hang_up();
    const auto deadline = Clock::now() + kAttemptLimit;
    const auto left = [deadline] {
      return std::max(kAtLeast, std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now()));
    };
    nk::UniqueFd fd = nk::tcp_connect_timeout(settings_.broker, settings_.port, left());
    nk::set_io_timeout(fd.get(), left());                    // for the TLS handshake
    auto client = std::make_unique<nk::MqttClient>(secure(std::move(fd)), options());
    client->on_ack([this](std::uint16_t id) { handlers_.acknowledged(id); });
    client->on_message([this](const nk::MqttMessage& message) { handlers_.command(message); });
    client->connect(left());
    // First listen, then say so: "online" means that commands arrive.
    client->subscribe(topics_.command, 1);
    client->publish({topics_.status, bytes("online"), 1, true});

    client_ = std::move(client);
    loop_.add(client_->fd(), EPOLLIN, [this](std::uint32_t) {
      guarded([this] { client_->process_readable(); });
    });
    tick_.arm(std::chrono::seconds(1), std::chrono::seconds(1));
  }

  // Sends a reading with QoS 1 and returns its packet id. nullopt: there is no connection, or it
  // broke just now, and lost() will follow. Never throws because of the network.
  std::optional<std::uint16_t> publish_reading(const std::string& json) {
    std::optional<std::uint16_t> id;
    guarded([&] { id = client_->publish({topics_.telemetry, bytes(json), 1, false}); });
    return id;
  }

  // A planned goodbye. DISCONNECT makes the broker drop the will, so we say "offline" ourselves.
  void say_goodbye() {
    guarded([this] {
      client_->publish({topics_.status, bytes("offline"), 1, true});
      loop_.remove(client_->fd());
      client_->disconnect();
    });
    hang_up();
  }

  // Drops the connection without a word. If there was one, the broker publishes the will.
  void hang_up() {
    if (client_) loop_.remove(client_->fd());
    client_.reset();
    broken_ = false;
    tick_.disarm();
    report_loss_.disarm();
  }

 private:
  using Clock = std::chrono::steady_clock;

  std::unique_ptr<nk::Stream> secure(nk::UniqueFd fd) const {
    if (!tls_) return std::make_unique<nk::TcpStream>(std::move(fd));
    return nk::TlsStream::connect(*tls_, std::move(fd), settings_.broker);
  }

  nk::MqttOptions options() const {
    nk::MqttOptions options;
    options.client_id = settings_.device_id;
    if (!settings_.password.empty()) {
      options.username = settings_.user;
      options.password = settings_.password;
    }
    options.keep_alive = settings_.keep_alive;
    options.will = nk::MqttMessage{topics_.status, bytes("offline"), 1, true};
    return options;
  }

  // Runs something that needs the connection. Whatever goes wrong ends the connection.
  template <class Action>
  void guarded(Action action) {
    if (!client_ || broken_) return;
    try {
      action();
    } catch (const std::exception& problem) {
      fail(problem.what());
    }
  }

  // We may be deep inside client_->process_readable() here: an acknowledgement made the device send
  // the next reading, and that failed. Destroying the client now would pull the floor from under
  // its own function. So only make a note. The loop comes back to it when nobody is inside.
  void fail(const std::string& reason) {
    if (broken_) return;   // the first reason is the interesting one
    broken_ = true;
    reason_ = reason;
    loop_.remove(client_->fd());
    report_loss_.arm(std::chrono::milliseconds(0));
  }

  static nk::Bytes bytes(std::string_view text) { return nk::Bytes(text.begin(), text.end()); }

  nk::EventLoop& loop_;
  const Settings& settings_;
  SentinelTopics topics_;
  Handlers handlers_;
  std::optional<nk::TlsContext> tls_;
  nk::TimerFd tick_, report_loss_;
  std::unique_ptr<nk::MqttClient> client_;   // null = not connected
  bool broken_ = false;                      // connected once, and only waiting for its burial
  std::string reason_;
};
