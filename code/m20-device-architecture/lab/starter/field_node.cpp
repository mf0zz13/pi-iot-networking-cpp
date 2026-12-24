// GIVEN, and finished: it works as soon as your three headers do.
// A thermometer for the field. It measures all the time, reports over MQTT when it can, and keeps
// its readings when it cannot. Topics and payloads are the table from module 17.
//   field_node SETTINGS_FILE
// The broker's password comes from the environment variable MQTT_PASSWORD, as in module 17.
//
// The LEDs show the state, see leds_for(). Button: measure and report now.
#include <sys/epoll.h>
#include <sys/timex.h>

#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

#include "nk/backoff.hpp"
#include "nk/bench.hpp"
#include "nk/config.hpp"
#include "nk/connect.hpp"
#include "nk/event_loop.hpp"
#include "nk/json.hpp"
#include "nk/mqtt.hpp"
#include "nk/signals.hpp"
#include "nk/spool.hpp"
#include "nk/state_machine.hpp"
#include "nk/stream.hpp"
#include "nk/timer.hpp"
#include "nk/tls.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using nk::DeviceEvent;
using nk::DeviceState;

constexpr auto kAnswerLimit = 5s;            // for the TCP connection, the handshake and each answer
constexpr std::size_t kMaxUndated = 1000;    // readings that wait for the clock

// Module 16: below 16 seconds of estimated error, somebody has set this clock. The bench is the right
// place for adjtimex(). The service that you write in module 21 is not: this call can also SET the
// clock, so the service must not make it. Module 22 asks in another way.
bool clock_is_set() {
  timex state{};
  if (::adjtimex(&state) < 0) nk::throw_errno("adjtimex");
  return state.maxerror < 16'000'000;
}

// Everything that differs from device to device. All of it is read, and checked, at the start.
struct Settings {
  std::string device_id, broker, ca_file, spool_file;
  std::uint16_t port;
  std::chrono::seconds interval, save_every;
  std::size_t spool_max;

  explicit Settings(const nk::Config& config)
      : device_id(config.require("device_id")),
        broker(config.require("broker")),
        ca_file(config.get_or("ca_file", "")),
        spool_file(config.require("spool_file")),
        port(static_cast<std::uint16_t>(in_range(config, "port", 8883, 1, 65535))),
        interval(in_range(config, "interval_s", 10, 1, 3600)),
        save_every(in_range(config, "save_every_s", 60, 1, 3600)),
        spool_max(static_cast<std::size_t>(in_range(config, "spool_max", 8640, 1, 100'000))) {
    const auto allowed = "abcdefghijklmnopqrstuvwxyz0123456789-";
    if (device_id.empty() || device_id.size() > 32 ||
        device_id.find_first_not_of(allowed) != std::string::npos) {
      throw nk::ParseError("config: device_id: use 1 to 32 of a-z, 0-9 and -");
    }
  }

  static long in_range(const nk::Config& config, const std::string& key, long def, long low, long high) {
    const long value = config.get_int(key, def);
    if (value < low || value > high) {
      throw nk::ParseError("config: '" + key + "' must be " + std::to_string(low) + " to " + std::to_string(high));
    }
    return value;
  }
};

class FieldNode {
 public:
  FieldNode(nk::EventLoop& loop, nk::Bench& bench) : loop_(loop), bench_(bench) {
    show();
    on_timer(retry_, [this] { handle(DeviceEvent::RetryTimer); });
    on_timer(measure_, [this] { measure(); });
    on_timer(save_, [this] { save(); });
    on_timer(tick_, [this] { guarded([this] { mqtt_->tick(); }); });
    on_timer(lost_, [this] { handle(DeviceEvent::ConnectionLost); });
    loop_.add(bench_.button->fd(), EPOLLIN, [this](std::uint32_t) {
      while (const auto event = bench_.button->read_event()) {
        if (event->pressed && settings_) measure();
      }
    });
  }

  // Everything that can be wrong before the first connection is found out here.
  void boot(const std::string& settings_file) {
    try {
      settings_.emplace(nk::Config::load(settings_file));
      if (!settings_->ca_file.empty()) tls_ = nk::TlsContext::client(settings_->ca_file);
      spool_.emplace(settings_->spool_file, settings_->spool_max);
      std::cout << settings_->device_id << ": " << spool_->size() << " readings from last time" << std::endl;
      measure_.arm(0ms, settings_->interval);
      save_.arm(settings_->save_every, settings_->save_every);
      handle(DeviceEvent::BootOk);
    } catch (const std::exception& problem) {
      std::cout << problem.what() << std::endl;
      settings_.reset();
      handle(DeviceEvent::BootFailed);
    }
  }

  void stop() { handle(DeviceEvent::StopRequested); }

 private:
  // The only function that changes state_. What a state means is what happens on the way in.
  void handle(DeviceEvent event) {
    const DeviceState before = state_;
    state_ = nk::next_state(state_, event);
    if (state_ == before) return;
    std::cout << to_string(before) << " --" << to_string(event) << "--> " << to_string(state_) << std::endl;
    show();
    switch (state_) {
      case DeviceState::Connecting: connect(); break;
      case DeviceState::Online: backoff_.reset(); send_next(); break;
      case DeviceState::Backoff: hang_up(); wait_for_retry(); break;
      case DeviceState::Stopping: say_goodbye(); break;
      case DeviceState::Booting:
      case DeviceState::Fault: break;
    }
  }

  void show() {
    const nk::LedPattern leds = nk::leds_for(state_);
    bench_.red->set(leds.red);
    bench_.yellow->set(leds.yellow);
    bench_.green->set(leds.green);
  }

  // --- readings: measured -> undated_ (no clock yet) -> fresh_ (memory) -> spool_ (card) -> broker

  struct Undated {
    nk::Reading reading;
    Clock::time_point when;   // the steady clock is right from the first second
  };

  void measure() {
    try {
      undated_.push_back({bench_.temperature->read(), Clock::now()});
      if (undated_.size() > kMaxUndated) undated_.pop_front();
    } catch (const std::exception& problem) {   // a loose sensor wire is not a network problem
      std::cout << "sensor: " << problem.what() << std::endl;
    }
    if (!bench_.simulated && !clock_is_set()) return;
    for (; !undated_.empty(); undated_.pop_front()) {
      auto& [reading, when] = undated_.front();
      const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - when);
      reading.unix_ms = nk::unix_ms_now() - age.count();
      fresh_.push_back(telemetry_json(reading));
    }
    guarded([this] { send_next(); });
  }

  static std::string telemetry_json(const nk::Reading& reading) {
    return nk::JsonObject()
        .add("metric", reading.metric)
        .add("value", std::round(reading.value * 1000) / 1000)
        .add("unit", reading.unit)
        .add("time_ms", reading.unix_ms)
        .str();
  }

  // The only place that writes to the card: once every save_every_s, and before we stop. While
  // the broker answers there is nothing to save, and the card is left alone.
  void save() {
    if (!spool_) return;
    // Online with an empty spool: what is in fresh_ will be confirmed in a moment.
    const std::size_t count = state_ == DeviceState::Online && spool_->size() == 0 ? 0 : fresh_.size();
    if (count == 0 && !spool_changed_) return;
    try {
      const std::size_t dropped = spool_->dropped();
      for (std::size_t i = 0; i < count; ++i) {
        spool_->append(fresh_.front());
        fresh_.pop_front();
      }
      spool_->sync();
      spool_changed_ = false;
      if (spool_->dropped() != dropped) in_flight_.reset();   // perhaps it was the one we just sent
      std::cout << "saved " << count << ", waiting on the card: " << spool_->size()
                << ", dropped: " << spool_->dropped() << std::endl;
    } catch (const std::exception& problem) {   // a full card, for example: keep them, try again
      std::cout << problem.what() << std::endl;
    }
    guarded([this] { send_next(); });
  }

  // One reading at a time, oldest first: the card before the memory. It stays where it is until
  // the broker has confirmed it.
  void send_next() {
    if (state_ != DeviceState::Online || in_flight_) return;
    std::optional<std::string> record = spool_->front();
    if (!record && !fresh_.empty()) record = fresh_.front();
    if (!record) return;
    in_flight_ = mqtt_->publish({topic("telemetry"), text(*record), 1, false});
  }

  void on_ack(std::uint16_t id) {
    if (id != in_flight_) return;
    in_flight_.reset();
    if (spool_->size() > 0) {
      spool_->pop_front();
      spool_changed_ = true;
      ++caught_up_;
      // Only changes are worth a line. A line for every reading would end up on the card, too.
      if (spool_->size() == 0) std::cout << "caught up: " << caught_up_ << " readings from the card" << std::endl;
    } else {
      fresh_.pop_front();
    }
    send_next();
  }

  // --- the connection

  void connect() {
    try {
      nk::UniqueFd fd = nk::tcp_connect_timeout(settings_->broker, settings_->port, kAnswerLimit);
      nk::set_io_timeout(fd.get(), kAnswerLimit);
      std::unique_ptr<nk::Stream> stream;
      if (tls_) stream = nk::TlsStream::connect(*tls_, std::move(fd), settings_->broker);
      else stream = std::make_unique<nk::TcpStream>(std::move(fd));

      nk::MqttOptions options;
      options.client_id = settings_->device_id;
      if (const char* password = std::getenv("MQTT_PASSWORD")) {
        options.username = settings_->device_id;
        options.password = password;
      }
      options.will = nk::MqttMessage{topic("status"), text("offline"), 1, true};
      mqtt_ = std::make_unique<nk::MqttClient>(std::move(stream), options);
      mqtt_->on_ack([this](std::uint16_t id) { on_ack(id); });
      mqtt_->on_message([this](const nk::MqttMessage& message) { obey(message); });
      mqtt_->connect(kAnswerLimit);
      mqtt_->subscribe(topic("command"), 1);
      mqtt_->publish({topic("status"), text("online"), 1, true});
      loop_.add(mqtt_->fd(), EPOLLIN, [this](std::uint32_t) {
        guarded([this] { mqtt_->process_readable(); });
      });
      tick_.arm(1s, 1s);
    } catch (const std::exception& problem) {
      std::cout << problem.what() << std::endl;
      return handle(DeviceEvent::ConnectFailed);
    }
    guarded([this] { handle(DeviceEvent::Connected); });
  }

  void obey(const nk::MqttMessage& message) {
    try {
      const auto fields = nk::parse_flat_json(nk::to_text(message.payload));
      const auto cmd = fields.find("cmd");
      if (message.retain || cmd == fields.end() || cmd->second != "report") throw nk::ParseError("not for me");
      measure();
    } catch (const nk::ParseError& problem) {
      std::cout << "command ignored: " << problem.what() << std::endl;
    }
  }

  // Runs something that needs the broker. Whatever goes wrong ends this connection, but not here:
  // we may be inside mqtt_->process_readable(), which has called obey(), which has called us.
  // Deleting *mqtt_ now would delete an object whose function is still running. So only make a
  // note, and let a timer with 0 ms report the loss on the next turn of the loop.
  template <class Action>
  void guarded(Action action) {
    if (!mqtt_ || broken_) return;
    try {
      action();
    } catch (const std::exception& problem) {
      if (broken_) return;   // the first problem is the interesting one
      broken_ = true;
      std::cout << problem.what() << std::endl;
      loop_.remove(mqtt_->fd());
      lost_.arm(0ms);
    }
  }

  void hang_up() {
    if (mqtt_) loop_.remove(mqtt_->fd());
    mqtt_.reset();
    broken_ = false;
    lost_.disarm();
    tick_.disarm();
    in_flight_.reset();   // not confirmed, so it will be sent again
  }

  void wait_for_retry() {
    const auto delay = backoff_.next();
    std::cout << "next try in " << delay.count() << " ms" << std::endl;
    retry_.arm(delay);
  }

  void say_goodbye() {
    save();
    if (mqtt_) {
      try {
        mqtt_->publish({topic("status"), text("offline"), 1, true});
        loop_.remove(mqtt_->fd());
      } catch (const std::exception&) {   // then the broker publishes the will
      }
      mqtt_->disconnect();
    }
    loop_.stop();
  }

  // --- small helpers

  std::string topic(const std::string& what) const { return "sentinel/" + settings_->device_id + "/" + what; }
  static nk::Bytes text(std::string_view s) { return nk::Bytes(s.begin(), s.end()); }

  template <class Action>
  void on_timer(nk::TimerFd& timer, Action action) {
    loop_.add(timer.fd(), EPOLLIN, [&timer, action](std::uint32_t) {
      timer.acknowledge();
      action();
    });
  }

  nk::EventLoop& loop_;
  nk::Bench& bench_;
  DeviceState state_ = DeviceState::Booting;
  std::optional<Settings> settings_;          // empty until boot() has succeeded
  std::optional<nk::TlsContext> tls_;
  std::optional<nk::Spool> spool_;
  bool spool_changed_ = false;                // popped something since the last sync()
  std::deque<Undated> undated_;
  std::deque<std::string> fresh_;
  std::optional<std::uint16_t> in_flight_;    // the packet id of the reading we have sent
  std::size_t caught_up_ = 0;
  nk::Backoff backoff_{1s, 60s};
  nk::TimerFd retry_, measure_, save_, tick_, lost_;
  std::unique_ptr<nk::MqttClient> mqtt_;      // null = not connected
  bool broken_ = false;                       // mqtt_ has failed, and lost_ will report it
};

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: field_node SETTINGS_FILE\n";
    return 2;
  }
  try {
    nk::SignalFd signals({SIGINT, SIGTERM});
    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    FieldNode node(loop, bench);
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      if (signals.read_signal()) node.stop();
    });
    // All three LEDs are on now. Give a person one second to see that none is broken.
    nk::TimerFd lamp_test;
    lamp_test.arm(1s);
    loop.add(lamp_test.fd(), EPOLLIN, [&](std::uint32_t) {
      lamp_test.acknowledge();
      node.boot(argv[1]);
    });
    loop.run();
    std::cout << "goodbye" << std::endl;
  } catch (const std::exception& problem) {
    std::cerr << "field_node: " << problem.what() << "\n";
    return 1;
  }
}
