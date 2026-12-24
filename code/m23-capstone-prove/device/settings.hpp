// Everything that differs from device to device. All of it is read, and checked, at the start: a
// mistake in the file must show up now, with somebody watching, and not next month in the field.
#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>

#include "nk/bytes.hpp"
#include "nk/config.hpp"
#include "sentinel_topics.hpp"

struct Settings {
  std::string device_id;                  // topic level, MQTT client id and name on the network
  std::string broker;
  std::uint16_t port = 0;
  bool tls = true;
  std::string ca_file;                    // empty: the authorities that the system trusts
  std::string user, password;
  std::chrono::seconds keep_alive{};
  std::chrono::seconds interval{};        // between two measurements
  std::string spool_file;
  std::size_t spool_max = 0;
  std::chrono::seconds save_every{};      // how often the SD card may be written to
  std::string http_address;
  std::uint16_t http_port = 0;            // 0, here and below: any free port (for tests)
  std::uint16_t discovery_port = 0;
  std::string lan_address;                // our own address on the interface for discovery
};

// A whole number within limits, or ParseError.
inline long in_range(const nk::Config& config, const std::string& key, long def, long low, long high) {
  const long value = config.get_int(key, def);
  if (value < low || value > high) {
    throw nk::ParseError("config: '" + key + "' must be " + std::to_string(low) + " to " +
                         std::to_string(high));
  }
  return value;
}

inline std::uint16_t port_number(const nk::Config& config, const std::string& key, long def, long low) {
  return static_cast<std::uint16_t>(in_range(config, key, def, low, 65535));
}

inline Settings read_settings(const nk::Config& config) {
  Settings s;
  s.device_id = config.require("device_id");
  if (!valid_device_id(s.device_id)) {
    throw nk::ParseError("config: 'device_id': use 1 to 32 of a-z, 0-9 and -");
  }

  s.broker = config.require("broker");
  s.port = port_number(config, "port", 8883, 1);
  s.tls = config.get_bool("tls", true);
  // Without TLS, everybody on the way can read the password and send commands of their own. On the
  // inside of one machine there is nobody on the way.
  if (!s.tls && s.broker != "localhost" && s.broker != "127.0.0.1") {
    throw nk::ParseError("config: 'tls = false' is only for a broker on this Pi");
  }
  s.ca_file = config.get_or("ca_file", "");
  s.user = config.get_or("user", s.device_id);
  // Not from the file: people copy settings files, and send them to somebody who is helping.
  if (const char* password = std::getenv("MQTT_PASSWORD")) s.password = password;
  s.keep_alive = std::chrono::seconds(in_range(config, "keep_alive_s", 30, 2, 3600));

  s.interval = std::chrono::seconds(in_range(config, "interval_s", 10, 1, 3600));
  s.spool_file = config.require("spool_file");
  s.spool_max = static_cast<std::size_t>(in_range(config, "spool_max", 8640, 1, 100'000));
  s.save_every = std::chrono::seconds(in_range(config, "save_every_s", 60, 1, 3600));

  s.http_address = config.get_or("http_address", "127.0.0.1");   // open it on purpose, or not at all
  s.http_port = port_number(config, "http_port", 8080, 0);
  s.discovery_port = port_number(config, "discovery_port", 7011, 0);
  s.lan_address = config.get_or("lan_address", "0.0.0.0");
  return s;
}
