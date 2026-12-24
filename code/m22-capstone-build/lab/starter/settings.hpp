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
#include "todo.hpp"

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
  // TODO 1a (tutorial): fill every field of Settings, and refuse what cannot be right.
  todo("1a: read the settings");
  (void)config;
  return {};
}
