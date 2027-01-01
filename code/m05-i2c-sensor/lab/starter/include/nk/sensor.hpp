// M05 — sensors that return a reading with a name, a unit and a time.
#pragma once
#include <fcntl.h>
#include <unistd.h>

#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <string>
#include <system_error>
#include <utility>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/i2c.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

struct Reading {
  std::string metric;     // what was measured, e.g. "temperature"
  double value;
  std::string unit;       // e.g. "C"
  std::int64_t unix_ms;   // when: milliseconds since 1970-01-01 UTC
};

// The Pi 4B has no battery-backed clock, so this is wrong after boot until NTP has set it.
inline std::int64_t unix_ms_now() {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

struct Sensor {
  virtual ~Sensor() = default;
  virtual Reading read() = 0;
};

// The TMP102 sends 12 bits, most significant first, at the top of two bytes:
//   TTTTTTTT TTTT0000     one step is 1/16 degree Celsius; negative values: two's complement
// This only calculates. It does not check that the lowest four bits are 0.
inline double decode_tmp102(ByteView two_bytes) {
  // TODO 1: refuse anything but exactly 2 bytes with a ParseError. Then join the bytes, keep the
  // upper 12 bits, read them as a signed 12-bit number and convert the steps to degrees.
  (void)two_bytes;   // only silences "unused parameter"; delete it
  throw std::logic_error("TODO 1: decode_tmp102");
}

class Tmp102 : public Sensor {
 public:
  // Only refers to the bus: several chips can share it. The bus must live longer than this.
  explicit Tmp102(I2cBus& bus, std::uint8_t addr = 0x48) : bus_(bus), addr_(addr) {}

  Reading read() override {
    // TODO 3: read 2 bytes from the temperature register (0x00) of the chip at addr_, decode them,
    // and return a Reading with the metric "temperature" and the unit "C".
    throw std::logic_error("TODO 3: Tmp102::read");
  }

 private:
  I2cBus& bus_;
  std::uint8_t addr_;
};

// The temperature of the Pi's processor. The kernel shows it as a file with text such as
// "48312\n", in thousandths of a degree. Expect far more than room temperature, which is why
// the metric has a different name.
class CpuTempSensor : public Sensor {
 public:
  explicit CpuTempSensor(std::string path = "/sys/class/thermal/thermal_zone0/temp")
      : path_(std::move(path)) {}

  Reading read() override {
    // Open it again for each reading: the kernel produces the text when the file is read.
    const std::string what = "CPU temperature in " + path_;   // before the calls: it may change errno
    const UniqueFd fd(::open(path_.c_str(), O_RDONLY | O_CLOEXEC));
    if (!fd) throw_errno(what);
    char text[32];
    ssize_t size = ::read(fd.get(), text, sizeof text);
    while (size < 0 && errno == EINTR) size = ::read(fd.get(), text, sizeof text);
    if (size < 0) throw_errno(what);
    // TODO 4: `text` now holds `size` characters, and no '\0' after them. Apart from one newline
    // at the end, all of them together must be one whole number. If not, throw a ParseError.
    // Return a Reading with the metric "cpu_temperature", the unit "C", and the value in degrees,
    // not thousandths.
    throw std::logic_error("TODO 4: CpuTempSensor::read");
  }

 private:
  std::string path_;
};

// A sine wave around `base`, 60 readings per round. It has no random part, so a test knows
// exactly what to expect: the first reading is always `base`.
class SimulatedSensor : public Sensor {
 public:
  explicit SimulatedSensor(double base = 21.0, double swing = 2.0) : base_(base), swing_(swing) {}

  Reading read() override {
    // TODO 5: return the next point of the wave, metric "temperature", unit "C".
    // One round is 2 * pi, divided into 60 readings. step_ says which reading this is; the
    // first is number 0. After number 59 comes number 0 again.
    throw std::logic_error("TODO 5: SimulatedSensor::read");
  }

 private:
  double base_;
  double swing_;
  int step_ = 0;
};

}  // namespace nk
