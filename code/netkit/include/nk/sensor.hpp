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
  if (two_bytes.size() != 2) throw ParseError("TMP102: expected 2 bytes");
  const std::uint32_t raw = static_cast<std::uint32_t>(ByteReader(two_bytes).u16()) >> 4;
  return sign_extend(raw, 12) * 0.0625;
}

class Tmp102 : public Sensor {
 public:
  // Only refers to the bus: several chips can share it. The bus must live longer than this.
  explicit Tmp102(I2cBus& bus, std::uint8_t addr = 0x48) : bus_(bus), addr_(addr) {}

  Reading read() override {
    constexpr std::uint8_t temperature_register = 0x00;
    const Bytes raw = bus_.read_register(addr_, temperature_register, 2);
    return {"temperature", decode_tmp102(raw), "C", unix_ms_now()};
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
    const char* end = text + size;
    if (size > 0 && end[-1] == '\n') --end;   // the kernel ends its text with a newline
    int millidegrees = 0;
    const auto result = std::from_chars(text, end, millidegrees);
    if (result.ec != std::errc{} || result.ptr != end) {   // without `ptr`, "48.212" counts as 48
      throw ParseError(path_ + ": not a whole number");
    }
    return {"cpu_temperature", millidegrees / 1000.0, "C", unix_ms_now()};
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
    const double angle = 2.0 * std::numbers::pi * step_ / 60.0;
    step_ = (step_ + 1) % 60;
    return {"temperature", base_ + swing_ * std::sin(angle), "C", unix_ms_now()};
  }

 private:
  double base_;
  double swing_;
  int step_ = 0;
};

}  // namespace nk
