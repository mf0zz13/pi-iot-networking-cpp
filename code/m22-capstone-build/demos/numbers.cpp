// What do the settings of a device mean in bytes, hours and card writes?
//   numbers INTERVAL_S SAVE_EVERY_S SPOOL_MAX ROUND_TRIP_MS
#include <cstdlib>
#include <iostream>
#include <string>

#include "nk/json.hpp"
#include "nk/mqtt.hpp"
#include "nk/sensor.hpp"

int main(int argc, char** argv) {
  if (argc != 5) {
    std::cerr << "usage: numbers INTERVAL_S SAVE_EVERY_S SPOOL_MAX ROUND_TRIP_MS\n";
    return 2;
  }
  const double interval = std::atof(argv[1]), save_every = std::atof(argv[2]);
  const double spool_max = std::atof(argv[3]), round_trip = std::atof(argv[4]);
  if (interval <= 0 || save_every <= 0 || spool_max <= 0 || round_trip <= 0) {
    std::cerr << "all four must be positive numbers\n";
    return 2;
  }

  // Not a guess: we build one real packet and count its bytes.
  const nk::Reading reading = nk::SimulatedSensor().read();
  const std::string json = nk::JsonObject()
                               .add("metric", reading.metric)
                               .add("value", 21.438)
                               .add("unit", reading.unit)
                               .add("time_ms", reading.unix_ms)
                               .str();
  const nk::MqttMessage message{"sentinel/sentinel-01/telemetry", nk::Bytes(json.begin(), json.end()), 1};
  const double packet = static_cast<double>(nk::encode_publish(message, 1).size());

  const double day = 86400;
  std::cout << "one reading:            " << json.size() << " bytes of JSON, " << packet << " as MQTT packet\n"
            << "per day:                " << day / interval << " readings, "
            << day / interval * packet / 1e6 << " MB\n"
            << "outage without loss:    " << spool_max * interval / 3600 << " hours\n"
            << "spool file, full:       " << spool_max * static_cast<double>(json.size() + 8) / 1e6 << " MB\n"
            << "card writes in outage:  " << day / save_every << " per day\n"
            << "a power cut may cost:   " << save_every / interval << " readings\n"
            << "catching up after it:   " << spool_max * round_trip / 1000 / 60 << " minutes\n";
}
