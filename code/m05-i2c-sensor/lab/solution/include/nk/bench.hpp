// M05 — the whole breadboard in one struct, real or simulated.
#pragma once
#include <unistd.h>

#include <cstdlib>
#include <iostream>
#include <memory>
#include <string_view>
#include <system_error>
#include <utility>

#include "nk/gpio.hpp"
#include "nk/i2c.hpp"
#include "nk/sensor.hpp"

namespace nk {

struct Bench {
  std::unique_ptr<OutputPin> red, yellow, green;
  std::unique_ptr<InputPin> button;
  std::unique_ptr<I2cBus> bus;           // never null
  std::unique_ptr<Sensor> temperature;   // may use *bus. Destroyed before it: the last member goes first
  bool simulated;
};

namespace detail {

inline Bench open_simulated_bench() {
  auto bus = std::make_unique<FakeI2cBus>();
  bus->set_register(0x48, 0x00, {0x15, 0x00});   // a TMP102 that always says 21.0 degrees
  return {std::make_unique<FakeOutput>("red", true),
          std::make_unique<FakeOutput>("yellow", true),
          std::make_unique<FakeOutput>("green", true),
          std::make_unique<FakeInput>(),
          std::move(bus),
          std::make_unique<SimulatedSensor>(),
          true};
}

inline Bench open_real_bench() {
  Bench bench{std::make_unique<GpioOutput>(17), std::make_unique<GpioOutput>(27),
              std::make_unique<GpioOutput>(22), std::make_unique<GpioInput>(23),
              nullptr, nullptr, false};
  // The course must not stop because the TMP102 is missing or I2C is not switched on yet.
  try {
    bench.bus = std::make_unique<LinuxI2cBus>();
    bench.temperature = std::make_unique<Tmp102>(*bench.bus);
    bench.temperature->read();           // does it answer?
  } catch (const std::system_error& problem) {
    std::cerr << "No TMP102 (" << problem.what() << "): using the CPU temperature instead\n";
    if (!bench.bus) bench.bus = std::make_unique<FakeI2cBus>();   // a bus without any device
    bench.temperature = std::make_unique<CpuTempSensor>();
  }
  return bench;
}

}  // namespace detail

// NK_SIM=1 in the environment, or a machine without GPIO, gives fake parts.
inline Bench open_bench() {
  const char* sim = std::getenv("NK_SIM");
  const bool wanted = sim != nullptr && std::string_view(sim) == "1";
  const bool has_gpio = ::access("/dev/gpiochip0", F_OK) == 0;
  return wanted || !has_gpio ? detail::open_simulated_bench() : detail::open_real_bench();
}

}  // namespace nk
