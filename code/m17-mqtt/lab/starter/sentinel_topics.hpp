// GIVEN. The Sentinel topic table from lesson 5 as code: names, payloads and commands. There is
// no network in here, so the tests can check it without a broker.
#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <string_view>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/json.hpp"
#include "nk/sensor.hpp"

// An id becomes one level of a topic. A '/' or a wildcard in it would lead us, or the broker's
// access rules, to somebody else's topics.
inline bool valid_device_id(std::string_view id) {
  const auto allowed = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
  };
  return !id.empty() && id.size() <= 32 && std::all_of(id.begin(), id.end(), allowed);
}

struct SentinelTopics {
  std::string status, telemetry, command;

  explicit SentinelTopics(const std::string& device_id) {
    if (!valid_device_id(device_id)) {
      throw std::invalid_argument("device id: use 1 to 32 of a-z, 0-9 and -");
    }
    const std::string base = "sentinel/" + device_id + "/";
    status = base + "status";
    telemetry = base + "telemetry";
    command = base + "command";
  }
};

// Rounded to three decimals. The TMP102 measures in steps of 0.0625 degrees anyway.
inline std::string telemetry_json(const nk::Reading& reading) {
  return nk::JsonObject()
      .add("metric", reading.metric)
      .add("value", std::round(reading.value * 1000) / 1000)
      .add("unit", reading.unit)
      .add("time_ms", reading.unix_ms)
      .str();
}

// {"cmd":"led","led":"red","on":true}      also yellow and green, and "on":false
// Returns a line for the log. Throws ParseError, and changes nothing, for everything else.
inline std::string apply_command(nk::Bench& bench, std::string_view json) {
  const auto fields = nk::parse_flat_json(json);
  const auto field = [&](const std::string& key) {
    const auto it = fields.find(key);
    if (it == fields.end()) throw nk::ParseError("command without \"" + key + "\"");
    return it->second;
  };
  if (field("cmd") != "led") throw nk::ParseError("unknown command " + field("cmd"));
  const std::string colour = field("led"), on = field("on");
  if (on != "true" && on != "false") throw nk::ParseError("\"on\" must be true or false");
  nk::OutputPin* const led = colour == "red"      ? bench.red.get()
                             : colour == "yellow" ? bench.yellow.get()
                             : colour == "green"  ? bench.green.get()
                                                  : nullptr;
  if (led == nullptr) throw nk::ParseError("no led called " + colour);
  led->set(on == "true");
  return colour + (on == "true" ? " on" : " off");
}
