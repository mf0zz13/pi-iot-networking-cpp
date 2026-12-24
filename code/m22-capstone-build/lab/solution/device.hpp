// The device itself. It owns the state and the parts, and connects them: a reading comes from the
// sensor, waits in the outbox, leaves through the uplink. No part knows any other part.
#pragma once
#include <sys/epoll.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>

#include "beacon.hpp"
#include "nk/backoff.hpp"
#include "nk/bench.hpp"
#include "nk/config.hpp"
#include "nk/event_loop.hpp"
#include "nk/json.hpp"
#include "nk/log.hpp"
#include "nk/mqtt.hpp"
#include "nk/sd_notify.hpp"
#include "nk/state_machine.hpp"
#include "nk/timer.hpp"
#include "outbox.hpp"
#include "sentinel_topics.hpp"
#include "settings.hpp"
#include "stamper.hpp"
#include "status_page.hpp"
#include "uplink.hpp"
#include "version.hpp"

class Device {
 public:
  Device(nk::EventLoop& loop, nk::Bench& bench, std::string settings_file)
      : loop_(loop), bench_(bench), settings_file_(std::move(settings_file)) {
    on_timer(lamp_test_, [this] { boot(); });
    on_timer(retry_, [this] { handle(nk::DeviceEvent::RetryTimer); });
    on_timer(measure_, [this] { measure(); });
    on_timer(save_, [this] { save(); });
    on_timer(watchdog_, [] { nk::sd_notify("WATCHDOG=1"); });
    loop_.add(bench_.button->fd(), EPOLLIN, [this](std::uint32_t) {
      while (const auto event = bench_.button->read_event()) {
        if (event->pressed) pressed();
      }
    });
    // Booting shows all three LEDs. Give a person one second to see that none is broken.
    show();
    lamp_test_.arm(std::chrono::seconds(1));
  }
  Device(const Device&) = delete;
  Device& operator=(const Device&) = delete;

  void stop() { handle(nk::DeviceEvent::StopRequested); }

 private:
  using Clock = std::chrono::steady_clock;
  static constexpr std::chrono::seconds kStable{30};   // online for this long = the trouble is over

  // Everything that can be wrong before the first connection is found out here.
  void boot() {
    try {
      settings_ = read_settings(nk::Config::load(settings_file_));
      outbox_.emplace(settings_.spool_file, settings_.spool_max);
      uplink_.emplace(loop_, settings_,
                      Uplink::Handlers{[this](std::uint16_t id) { acknowledged(id); },
                                       [this](const nk::MqttMessage& message) { obey(message); },
                                       [this](const std::string& reason) {
                                         nk::log(nk::LogLevel::Warning, reason);
                                         handle(nk::DeviceEvent::ConnectionLost);
                                       }});
      page_.emplace(loop_, settings_, [this] { return snapshot(); });
      beacon_.emplace(loop_, settings_, page_->port());
    } catch (const std::exception& problem) {
      nk::log(nk::LogLevel::Error, problem.what());
      return handle(nk::DeviceEvent::BootFailed);
    }
    running_ = true;
    nk::log(nk::LogLevel::Info, settings_.device_id + ", version " + program_version() + ", " +
                                    std::to_string(outbox_->size()) + " readings from last time");
    nk::log(nk::LogLevel::Info, "status page on port " + std::to_string(page_->port()) +
                                    ", discovery on port " + std::to_string(beacon_->port()));
    measure_.arm(std::chrono::milliseconds(0), settings_.interval);
    save_.arm(settings_.save_every, settings_.save_every);

    report_ready();
    handle(nk::DeviceEvent::BootOk);
  }

  // Ready means "I do my job", and measuring is the job. A broker that is down must not make
  // systemd believe that WE are broken.
  void report_ready() {
    nk::sd_notify("READY=1");
    if (const auto interval = nk::watchdog_interval()) watchdog_.arm(*interval, *interval);
  }

  // The only function that changes state_. What a state means is what happens on the way in.
  void handle(nk::DeviceEvent event) {
    const nk::DeviceState before = state_;
    state_ = nk::next_state(state_, event);
    if (state_ == before) return;
    nk::log(nk::LogLevel::Info, std::string(to_string(before)) + " --" + to_string(event) + "--> " +
                                    to_string(state_));
    show();
    switch (state_) {
      case nk::DeviceState::Connecting: connect(); break;
      case nk::DeviceState::Online: came_online(); break;
      case nk::DeviceState::Backoff: wait_for_retry(); break;
      case nk::DeviceState::Stopping: say_goodbye(); break;
      case nk::DeviceState::Booting:
      case nk::DeviceState::Fault: break;
    }
  }

  // A command may switch an LED, but only until the next change of state. Then the state wins.
  void show() {
    const nk::LedPattern leds = nk::leds_for(state_);
    bench_.red->set(leds.red);
    bench_.yellow->set(leds.yellow);
    bench_.green->set(leds.green);
  }

  void connect() {
    try {
      uplink_->connect();
    } catch (const std::exception& problem) {
      nk::log(nk::LogLevel::Warning, problem.what());
      return handle(nk::DeviceEvent::ConnectFailed);
    }
    handle(nk::DeviceEvent::Connected);
  }

  void came_online() {
    online_since_ = Clock::now();
    beacon_->join();
    send_next();
  }

  void wait_for_retry() {
    uplink_->hang_up();
    outbox_->connection_lost();
    // Being connected is not enough. Two devices with the same id throw each other out all the
    // time, and each of them "connects successfully" every time.
    if (online_since_ && Clock::now() - *online_since_ >= kStable) backoff_.reset();
    online_since_.reset();
    const auto delay = backoff_.next();
    nk::log(nk::LogLevel::Info, "next try in " + std::to_string(delay.count()) + " ms");
    retry_.arm(delay);
  }

  void say_goodbye() {
    nk::sd_notify("STOPPING=1");
    if (running_) {
      save();                  // first what cannot be repeated, then the courtesies
      uplink_->say_goodbye();
    }
    loop_.stop();
  }

  // --- readings

  void measure() {
    if (!running_) return;
    try {
      last_ = bench_.temperature->read();
      stamper_.add(*last_);
      if (!sensor_ok_) nk::log(nk::LogLevel::Info, "sensor: answers again");
      sensor_ok_ = true;
    } catch (const std::exception& problem) {   // a loose wire is not a reason to stop
      last_.reset();
      if (sensor_ok_) nk::log(nk::LogLevel::Error, std::string("sensor: ") + problem.what());
      sensor_ok_ = false;                       // one line per change, not one per measurement
    }
    for (const nk::Reading& reading : stamper_.take(bench_.simulated || clock_is_set())) {
      outbox_->add(telemetry_json(reading));
    }
    send_next();
  }

  void send_next() {
    if (state_ != nk::DeviceState::Online) return;
    const auto reading = outbox_->next();
    if (!reading) return;
    if (const auto id = uplink_->publish_reading(*reading)) outbox_->sent(*id);
  }

  void acknowledged(std::uint16_t id) {
    if (!outbox_->acknowledged(id)) return;
    ++delivered_;
    send_next();
  }

  void save() {
    try {
      const std::size_t moved = outbox_->save(state_ == nk::DeviceState::Online);
      if (moved > 0) {
        nk::log(nk::LogLevel::Info, "saved " + std::to_string(moved) + ", waiting on the card: " +
                                        std::to_string(outbox_->on_card()));
      }
    } catch (const std::exception& problem) {   // a full card: keep them in memory and try again
      nk::log(nk::LogLevel::Error, problem.what());
    }
    send_next();                                // if a full spool dropped what was on its way
  }

  // --- people

  void pressed() {
    if (!running_) return;
    measure();
    if (last_) {
      nk::log(nk::LogLevel::Info, "button: " + last_->metric + " " + one_decimal(last_->value) + " " +
                                      last_->unit);
    }
    beacon_->announce();
  }

  // A bad command never changes anything and never costs us the connection.
  void obey(const nk::MqttMessage& message) {
    try {
      if (message.retain) throw nk::ParseError("a retained command is old news");
      const std::string text = nk::to_text(message.payload);
      const auto fields = nk::parse_flat_json(text);
      const auto cmd = fields.find("cmd");
      if (cmd != fields.end() && cmd->second == "report") {
        measure();
        nk::log(nk::LogLevel::Info, "command: report");
      } else {
        nk::log(nk::LogLevel::Info, "command: " + apply_command(bench_, text));
      }
    } catch (const nk::ParseError& problem) {
      nk::log(nk::LogLevel::Warning, std::string("command refused: ") + problem.what());
    }
  }

  Snapshot snapshot() const {
    Snapshot s;
    s.device = settings_.device_id;
    s.version = program_version();
    s.state = to_string(state_);
    s.uptime_s = std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - started_).count();
    s.last = last_;
    s.waiting = outbox_->size();
    s.delivered = delivered_;
    s.dropped = outbox_->dropped();
    s.red = bench_.red->get();
    s.yellow = bench_.yellow->get();
    s.green = bench_.green->get();
    return s;
  }

  template <class Action>
  void on_timer(nk::TimerFd& timer, Action action) {
    loop_.add(timer.fd(), EPOLLIN, [&timer, action](std::uint32_t) {
      timer.acknowledge();
      action();
    });
  }

  nk::EventLoop& loop_;
  nk::Bench& bench_;
  std::string settings_file_;
  nk::DeviceState state_ = nk::DeviceState::Booting;
  bool running_ = false;                      // boot() was successful: the parts below exist
  nk::TimerFd lamp_test_, retry_, measure_, save_, watchdog_;
  nk::Backoff backoff_{std::chrono::seconds(1), std::chrono::seconds(60)};
  const Clock::time_point started_ = Clock::now();
  std::optional<Clock::time_point> online_since_;

  Settings settings_;                         // the parts keep a reference to it, so it comes first
  Stamper stamper_;
  std::optional<nk::Reading> last_;
  bool sensor_ok_ = true;
  std::size_t delivered_ = 0;
  std::optional<Outbox> outbox_;
  std::optional<Uplink> uplink_;
  std::optional<StatusPage> page_;
  std::optional<Beacon> beacon_;
};
