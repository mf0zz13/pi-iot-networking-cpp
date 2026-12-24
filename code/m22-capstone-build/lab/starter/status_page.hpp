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
#include "todo.hpp"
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
  // TODO 6a: all fields under their own names, as in lab.md. The last reading goes in under its
  // metric, rounded to three decimals, and only if there is one.
  todo("6a: the facts as JSON");
  (void)s;
  return "{}\n";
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
    // TODO 6b: "/" is the page (to_html), "/api/status" is the JSON (to_json), all else is 404.
    // Both allow GET only. look_() gives you the facts of this moment.
    todo("6b: answer the visitor");
    (void)request;
    return {503, {{"Content-Type", "text/plain"}}, "This page is not built yet.\n"};
  }

  std::function<Snapshot()> look_;
  WebServer server_;
};
