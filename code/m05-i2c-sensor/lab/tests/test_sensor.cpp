// Tests for nk/sensor.hpp. The bus is a FakeI2cBus, and the CPU temperature is a small file.
#include "nk/sensor.hpp"

#include <cstdlib>
#include <string_view>

#include "nktest.hpp"

using nk::Bytes;

TEST_CASE("TODO 5: temperatures above zero") {
  CHECK_EQ(nk::decode_tmp102(Bytes{0x17, 0x50}), 23.3125);
  CHECK_EQ(nk::decode_tmp102(Bytes{0x19, 0x00}), 25.0);
  CHECK_EQ(nk::decode_tmp102(Bytes{0x00, 0x10}), 0.0625);
  CHECK_EQ(nk::decode_tmp102(Bytes{0x7F, 0xF0}), 127.9375);
  CHECK_EQ(nk::decode_tmp102(Bytes{0x00, 0x00}), 0.0);
}

TEST_CASE("TODO 5: temperatures below zero") {
  CHECK_EQ(nk::decode_tmp102(Bytes{0xFF, 0xF0}), -0.0625);
  CHECK_EQ(nk::decode_tmp102(Bytes{0xF6, 0x00}), -10.0);
  CHECK_EQ(nk::decode_tmp102(Bytes{0xC9, 0x00}), -55.0);
}

TEST_CASE("TODO 5: anything but two bytes is a ParseError") {
  CHECK_THROWS(nk::decode_tmp102(Bytes{}), nk::ParseError);
  CHECK_THROWS(nk::decode_tmp102(Bytes{0x19}), nk::ParseError);
  CHECK_THROWS(nk::decode_tmp102(Bytes{0x19, 0x00, 0x00}), nk::ParseError);
}

TEST_CASE("TODO 6: Tmp102 reads register 0 and labels the value (needs TODO 4 and 5)") {
  nk::FakeI2cBus bus;
  bus.set_register(0x48, 0x00, {0xFF, 0xF0});
  bus.set_register(0x48, 0x01, {0x60, 0xA0});
  nk::Tmp102 sensor(bus);
  const nk::Reading r = sensor.read();
  CHECK_EQ(r.metric, "temperature");
  CHECK_EQ(r.value, -0.0625);
  CHECK_EQ(r.unit, "C");
  CHECK(r.unix_ms > 1'600'000'000'000);   // some time after September 2020
  bus.set_register(0x48, 0x00, {0x19, 0x00});
  CHECK_EQ(sensor.read().value, 25.0);    // reads again each time, keeps no old value
}

TEST_CASE("TODO 6: Tmp102 uses the address it was given (needs TODO 4 and 5)") {
  nk::FakeI2cBus bus;
  bus.set_register(0x48, 0x00, {0x19, 0x00});
  bus.set_register(0x49, 0x00, {0x1E, 0x00});
  CHECK_EQ(nk::Tmp102(bus, 0x49).read().value, 30.0);
  nk::Tmp102 missing(bus, 0x4A);
  CHECK_THROWS(missing.read(), std::system_error);
}

// Writes `content` into a temporary file and lets a CpuTempSensor read it.
static nk::Reading cpu_reading(std::string_view content) {
  char path[] = "/tmp/nk_cpu_temp_XXXXXX";
  const nk::UniqueFd fd(::mkstemp(path));
  CHECK(::write(fd.get(), content.data(), content.size()) == static_cast<ssize_t>(content.size()));
  try {
    const nk::Reading reading = nk::CpuTempSensor(path).read();
    ::unlink(path);
    return reading;
  } catch (...) {
    ::unlink(path);
    throw;
  }
}

TEST_CASE("TODO 7: CpuTempSensor turns thousandths into degrees") {
  const nk::Reading r = cpu_reading("48312\n");
  CHECK_EQ(r.metric, "cpu_temperature");
  CHECK_EQ(r.value, 48.312);
  CHECK_EQ(r.unit, "C");
  CHECK_EQ(cpu_reading("-1500\n").value, -1.5);
}

TEST_CASE("TODO 7: text without a number is a ParseError") {
  CHECK_THROWS(cpu_reading("hot\n"), nk::ParseError);
  CHECK_THROWS(cpu_reading(""), nk::ParseError);
  CHECK_THROWS(nk::CpuTempSensor("/no/such/file").read(), std::system_error);
}

TEST_CASE("TODO 8: the first simulated reading is the base") {
  nk::SimulatedSensor sensor(20.0, 5.0);
  const nk::Reading r = sensor.read();
  CHECK_EQ(r.metric, "temperature");
  CHECK_EQ(r.value, 20.0);
  CHECK_EQ(r.unit, "C");
  CHECK(sensor.read().value > 20.0);   // the wave goes up first
}

TEST_CASE("TODO 8: the wave reaches base + swing and base - swing, then repeats after 60") {
  nk::SimulatedSensor sensor(20.0, 5.0);
  double highest = -1000, lowest = 1000;
  for (int i = 0; i < 60; ++i) {
    const double value = sensor.read().value;
    if (i == 15) CHECK(value > 24.999);   // a quarter of the way round: the top
    if (i == 45) CHECK(value < 15.001);   // three quarters: the bottom
    if (value > highest) highest = value;
    if (value < lowest) lowest = value;
  }
  CHECK(highest <= 25.0);
  CHECK(lowest >= 15.0);
  const double reading_number_60 = sensor.read().value;
  CHECK_EQ(reading_number_60, 20.0);
}

TEST_MAIN()
