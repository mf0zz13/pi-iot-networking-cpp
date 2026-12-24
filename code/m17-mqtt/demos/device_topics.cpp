// The Sentinel topic table as code: which names a device uses, what it sends, what it obeys.
// No network. We play a few commands and look at the decisions.
#include <algorithm>
#include <iostream>
#include <stdexcept>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"
#include "nk/json.hpp"
#include "nk/sensor.hpp"

// An id becomes one level of a topic. With "x/#" or "a/b" as an id, a device could end up in
// somebody else's topics. So we list what is allowed, and not what is forbidden.
bool valid_device_id(std::string_view id) {
  const auto allowed = [](char c) {
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-';
  };
  return !id.empty() && id.size() <= 32 && std::all_of(id.begin(), id.end(), allowed);
}

std::string topic(const std::string& device_id, const std::string& what) {
  if (!valid_device_id(device_id)) throw std::invalid_argument("bad device id " + device_id);
  return "sentinel/" + device_id + "/" + what;
}

// Decides what a command means, without doing it yet.
std::string understand(std::string_view json) {
  auto fields = nk::parse_flat_json(json);       // throws ParseError for anything but flat JSON
  if (fields["cmd"] != "led") throw nk::ParseError("unknown command");
  if (fields["on"] != "true" && fields["on"] != "false") throw nk::ParseError("on or off?");
  return "switch " + fields["led"] + (fields["on"] == "true" ? " on" : " off");
}

int main() {
  const std::string id = "sentinel-01";
  const nk::Reading reading = nk::SimulatedSensor().read();
  std::cout << topic(id, "telemetry") << "\n  "
            << nk::JsonObject()
                   .add("metric", reading.metric)
                   .add("value", reading.value)
                   .add("unit", reading.unit)
                   .add("time_ms", reading.unix_ms)
                   .str()
            << "\n";

  std::cout << topic(id, "command") << "\n";
  for (const char* json : {R"({"cmd":"led","led":"red","on":true})", R"({"cmd":"led","led":"red"})",
                           R"({"cmd":"reboot"})", "red on"}) {
    std::cout << "  " << json << "\n    ";
    try {
      std::cout << understand(json) << "\n";
    } catch (const nk::ParseError& problem) {
      std::cout << "ignored: " << problem.what() << "\n";
    }
  }
  try {
    topic("bench/#", "status");
  } catch (const std::invalid_argument& problem) {
    std::cout << problem.what() << "\n";
  }
}
