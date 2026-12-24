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
#include "todo.hpp"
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
    // TODO 1c (tutorial): read the settings, make the parts, start the timers. BootOk or BootFailed.
    todo("1c: boot");
  }

  // Ready means "I do my job", and measuring is the job. A broker that is down must not make
  // systemd believe that WE are broken.
  void report_ready() {
    // TODO 8b: tell systemd READY=1, and arm watchdog_ if somebody is watching (watchdog_interval).
    todo("8b: talk to systemd");
  }

  // The only function that changes state_. What a state means is what happens on the way in.
  void handle(nk::DeviceEvent event) {
    // TODO 1b (tutorial): next_state(), one line in the log, show(), and what the new state asks for.
    todo("1b: handle events");
    if (event == nk::DeviceEvent::StopRequested) loop_.stop();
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
    // TODO 3c: drop the connection, tell the outbox, and arm retry_ with the next delay of backoff_.
    // Before that, reset backoff_ if we had been online for at least kStable (online_since_).
    todo("3c: wait and try again");
  }

  void say_goodbye() {
    // TODO 1d (tutorial): save, say goodbye to the broker, stop the loop. TODO 8b: tell systemd first.
    todo("1d: save, then sign off");
    loop_.stop();
  }

  // --- readings

  void measure() {
    if (!running_) return;
    // TODO 2c: read the sensor into last_ and give a copy to stamper_. If the sensor fails, last_ is
    // empty, and the log gets one line per change (sensor_ok_). Then move every reading that can be
    // dated into the outbox as telemetry_json, and call send_next().
    todo("2c: measure");
  }

  void send_next() {
    // TODO 4a: if we are online and the outbox has a reading to send, publish it and tell the outbox.
    todo("4a: send readings");
  }

  void acknowledged(std::uint16_t id) {
    // TODO 4b: tell the outbox. If it was a reading, count it in delivered_ and send the next one.
    todo("4b: react to acknowledgements");
    (void)id;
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
    // TODO 5a: refuse retained messages. {"cmd":"report"} measures now; everything else is the business
    // of apply_command. Log "command: ..." or "command refused: ...", and let no ParseError out.
    todo("5a: obey commands");
    (void)message;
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
