// What the device says about itself: one page for people, one for programs. Read-only on purpose:
// there is no password here, so whoever wants to change something has to go through the broker.
#pragma once
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <utility>

#include "nk/event_loop.hpp"
#include "nk/http.hpp"
#include "nk/json.hpp"
#include "nk/sensor.hpp"
#include "settings.hpp"
#include "web_server.hpp"

// The facts at one moment. The page knows nothing else about the device.
struct Snapshot {
  std::string device, version, state;
  std::int64_t uptime_s = 0;
  std::optional<nk::Reading> last;   // empty: the sensor has not answered yet
  std::size_t waiting = 0;           // readings that the broker has not confirmed
  std::size_t delivered = 0;         // readings that it has confirmed, since the start
  std::size_t dropped = 0;           // readings lost because the spool was full
  bool red = false, yellow = false, green = false;
};

inline std::string to_json(const Snapshot& s) {
  nk::JsonObject json;
  json.add("device", s.device)
      .add("version", s.version)
      .add("state", s.state)
      .add("uptime_s", s.uptime_s)
      .add("waiting", s.waiting)
      .add("delivered", s.delivered)
      .add("dropped", s.dropped)
      .add("red", s.red)
      .add("yellow", s.yellow)
      .add("green", s.green);
  // "No value" is honest. A 0 would look like a cold day.
  if (s.last) json.add(s.last->metric, std::round(s.last->value * 1000) / 1000);
  return json.str() + "\n";
}

// GIVEN.
inline std::string one_decimal(double value) {
  std::ostringstream text;
  text << std::fixed << std::setprecision(1) << value;
  return text.str();
}

// GIVEN. All of this text is our own, and a device id has only harmless characters. Text from
// outside would have to be escaped first.
inline std::string to_html(const Snapshot& s) {
  const auto row = [](const std::string& name, const std::string& value) {
    return "<tr><td>" + name + "</td><td>" + value + "</td></tr>\n";
  };
  std::string html = R"(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width"><meta http-equiv="refresh" content="5">
)";
  html += "<title>" + s.device + "</title></head><body><h1>" + s.device + "</h1><table>\n";
  html += row("State", s.state) + row("Version", s.version);
  html += row("Running for", std::to_string(s.uptime_s) + " s");
  html += row("Temperature", s.last ? one_decimal(s.last->value) + " &deg;C" : "unknown");
  html += row("Waiting for the broker", std::to_string(s.waiting));
  html += row("Confirmed by the broker", std::to_string(s.delivered));
  html += row("Dropped", std::to_string(s.dropped));
  return html + "</table></body></html>\n";
}

class StatusPage {
 public:
  StatusPage(nk::EventLoop& loop, const Settings& settings, std::function<Snapshot()> look)
      : look_(std::move(look)),
        server_(loop, settings.http_address, settings.http_port,
                [this](const nk::HttpRequest& request) { return answer(request); }) {}

  std::uint16_t port() const { return server_.port(); }

 private:
  nk::HttpResponse answer(const nk::HttpRequest& request) const {
    const bool page = request.target == "/";
    if (!page && request.target != "/api/status") {
      return {404, {{"Content-Type", "text/plain"}}, "There is nothing here.\n"};
    }
    if (request.method != "GET") {
      return {405, {{"Content-Type", "text/plain"}, {"Allow", "GET"}}, "This page is read-only.\n"};
    }
    // Ask now, not earlier: the visitor wants to know how the device is at this moment.
    if (page) return {200, {{"Content-Type", "text/html; charset=utf-8"}}, to_html(look_())};
    return {200, {{"Content-Type", "application/json"}}, to_json(look_())};
  }

  std::function<Snapshot()> look_;
  WebServer server_;
};
