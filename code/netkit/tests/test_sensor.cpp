#include "nk/sensor.hpp"

#include <cstdlib>

#include "nktest.hpp"

using nk::Bytes;

TEST_CASE("TMP102 values from the datasheet") {
  CHECK_EQ(nk::decode_tmp102(Bytes{0x7F, 0xF0}), 127.9375);
  CHECK_EQ(nk::decode_tmp102(Bytes{0x64, 0x00}), 100.0);
  CHECK_EQ(nk::decode_tmp102(Bytes{0x19, 0x00}), 25.0);
  CHECK_EQ(nk::decode_tmp102(Bytes{0x00, 0x40}), 0.25);
  CHECK_EQ(nk::decode_tmp102(Bytes{0x00, 0x00}), 0.0);
  CHECK_EQ(nk::decode_tmp102(Bytes{0xFF, 0xC0}), -0.25);
  CHECK_EQ(nk::decode_tmp102(Bytes{0xE7, 0x00}), -25.0);
  CHECK_EQ(nk::decode_tmp102(Bytes{0xC9, 0x00}), -55.0);
  CHECK_THROWS(nk::decode_tmp102(Bytes{0x19}), nk::ParseError);
}

TEST_CASE("Tmp102 reads through the bus") {
  nk::FakeI2cBus bus;
  bus.set_register(0x48, 0, {0xFF, 0xF0});
  nk::Tmp102 sensor(bus);
  const nk::Reading r = sensor.read();
  CHECK_EQ(r.metric, "temperature");
  CHECK_EQ(r.value, -0.0625);
  CHECK_EQ(r.unit, "C");
  CHECK(r.unix_ms > 1'600'000'000'000);
  nk::Tmp102 missing(bus, 0x49);
  CHECK_THROWS(missing.read(), std::system_error);
}

static double cpu_value(const char* content) {
  char path[] = "/tmp/nk_cpu_temp_XXXXXX";
  const nk::UniqueFd fd(::mkstemp(path));
  const ssize_t size = static_cast<ssize_t>(std::string_view(content).size());
  CHECK(::write(fd.get(), content, static_cast<std::size_t>(size)) == size);
  try {
    const double value = nk::CpuTempSensor(path).read().value;
    ::unlink(path);
    return value;
  } catch (...) {
    ::unlink(path);
    throw;
  }
}

TEST_CASE("CpuTempSensor reads thousandths of a degree") {
  CHECK_EQ(cpu_value("48312\n"), 48.312);
  CHECK_EQ(cpu_value("-1500\n"), -1.5);
  CHECK_THROWS(cpu_value("hot\n"), nk::ParseError);
  CHECK_THROWS(cpu_value(""), nk::ParseError);
  CHECK_EQ(cpu_value("48312"), 48.312);
  CHECK_THROWS(cpu_value("48.212\n"), nk::ParseError);   // not 48 thousandths
  CHECK_THROWS(cpu_value("48312 C\n"), nk::ParseError);
  CHECK_THROWS(cpu_value("48312\n\n"), nk::ParseError);
  CHECK_THROWS(nk::CpuTempSensor("/no/such/file").read(), std::system_error);
}

TEST_CASE("SimulatedSensor is a repeatable wave") {
  nk::SimulatedSensor a(20.0, 5.0), b(20.0, 5.0);
  CHECK_EQ(a.read().value, 20.0);
  CHECK_EQ(b.read().value, 20.0);
  double highest = 0, lowest = 100;
  for (int i = 1; i < 60; ++i) {
    const double value = a.read().value;
    CHECK_EQ(value, b.read().value);
    highest = std::max(highest, value);
    lowest = std::min(lowest, value);
  }
  CHECK(highest > 24.99 && highest <= 25.0);
  CHECK(lowest < 15.01 && lowest >= 15.0);
  CHECK_EQ(a.read().value, 20.0);
}

TEST_MAIN()
