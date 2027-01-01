// Tests for nk/i2c.hpp and nk/sensor.hpp. No hardware needed: this program brings its own
// ioctl(), which plays the kernel and a chip at address 0x48, and the CPU's temperature is a
// small file.
#include <sys/syscall.h>

#include <algorithm>
#include <cstdarg>
#include <cstdlib>
#include <functional>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

#include "nk/bench.hpp"
#include "nk/i2c.hpp"
#include "nk/sensor.hpp"
#include "nktest.hpp"

using nk::Bytes;

[[noreturn]] static void fail(const std::string& message) { throw nktest::Failure{message}; }

static std::string hex(nk::ByteView bytes) {
  const char* const digits = "0123456789abcdef";
  std::string out;
  for (const std::uint8_t b : bytes) {
    if (!out.empty()) out += ' ';
    out += digits[b >> 4];
    out += digits[b & 0xF];
  }
  return out.empty() ? "(no bytes)" : out;
}

// ---- the pretend kernel ------------------------------------------------------------------

struct Message {
  unsigned address, flags;
  std::size_t length;
  Bytes sent;   // for a write: the bytes that went to the chip
};
static int transactions = 0;
static int failure = 0;   // if not 0: every transaction fails with this errno
static unsigned left_out = 0;   // so many messages at the end are not carried out
static std::vector<Message> seen;

// Answers every read with a0 a1 a2 …, and remembers what your code asked for.
extern "C" int ioctl(int, unsigned long command, ...) noexcept {
  va_list args;
  va_start(args, command);
  const auto* request = va_arg(args, const i2c_rdwr_ioctl_data*);
  va_end(args);
  if (command != I2C_RDWR) {
    errno = ENOTTY;
    return -1;
  }
  ++transactions;
  if (failure != 0) {
    errno = failure;
    return -1;
  }
  const unsigned carried_out = request->nmsgs - std::min(left_out, request->nmsgs);
  for (unsigned i = 0; i < carried_out; ++i) {
    const i2c_msg& m = request->msgs[i];
    if (m.addr != 0x48) {
      errno = EREMOTEIO;   // what the Pi's driver reports when nobody answers
      return -1;
    }
    Message copy{m.addr, m.flags, m.len, {}};
    if ((m.flags & I2C_M_RD) != 0) {
      for (unsigned b = 0; b < m.len; ++b) m.buf[b] = static_cast<std::uint8_t>(0xA0 + b);
    } else {
      copy.sent.assign(m.buf, m.buf + m.len);
    }
    seen.push_back(copy);
  }
  errno = 0;
  return static_cast<int>(carried_out);   // like the real one: how many messages were carried out
}

// The real read(), but the part of your buffer that it did not fill is full of sevens.
static bool sevens_behind = false;
extern "C" ssize_t read(int fd, void* buffer, std::size_t size) {
  const ssize_t got = ::syscall(SYS_read, fd, buffer, size);
  if (sevens_behind && got >= 0) std::fill_n(static_cast<char*>(buffer) + got, size - got, '7');
  return got;
}

static nk::LinuxI2cBus fresh_bus() {
  transactions = 0;
  failure = 0;
  left_out = 0;
  seen.clear();
  return nk::LinuxI2cBus("/dev/null");   // any file will do, because ioctl() is ours
}

struct Caught {
  std::string code = "no std::system_error";
  std::string text;
};

static Caught error_of(const std::function<void()>& action) {
  try {
    action();
  } catch (const std::system_error& e) {
    switch (e.code().value()) {
      case ENXIO: return {"ENXIO", e.what()};
      case EREMOTEIO: return {"EREMOTEIO", e.what()};
      case ETIMEDOUT: return {"ETIMEDOUT", e.what()};
      case EIO: return {"EIO", e.what()};
      default: return {e.what(), e.what()};
    }
  }
  return {};
}

// ---- TODO 1 ------------------------------------------------------------------------------

TEST_CASE("TODO 1: temperatures above zero") {
  CHECK_EQ(nk::decode_tmp102(Bytes{0x17, 0x50}), 23.3125);
  CHECK_EQ(nk::decode_tmp102(Bytes{0x19, 0x00}), 25.0);
  CHECK_EQ(nk::decode_tmp102(Bytes{0x00, 0x10}), 0.0625);
  CHECK_EQ(nk::decode_tmp102(Bytes{0x7F, 0xF0}), 127.9375);
  CHECK_EQ(nk::decode_tmp102(Bytes{0x00, 0x00}), 0.0);
}

TEST_CASE("TODO 1: temperatures below zero") {
  CHECK_EQ(nk::decode_tmp102(Bytes{0xFF, 0xF0}), -0.0625);
  CHECK_EQ(nk::decode_tmp102(Bytes{0xF6, 0x00}), -10.0);
  CHECK_EQ(nk::decode_tmp102(Bytes{0xC9, 0x00}), -55.0);
}

TEST_CASE("TODO 1: anything but two bytes is a ParseError") {
  CHECK_THROWS(nk::decode_tmp102(Bytes{}), nk::ParseError);
  CHECK_THROWS(nk::decode_tmp102(Bytes{0x19}), nk::ParseError);
  CHECK_THROWS(nk::decode_tmp102(Bytes{0x19, 0x00, 0x00}), nk::ParseError);
}

// ---- TODO 2 ------------------------------------------------------------------------------

TEST_CASE("TODO 2: the fake bus returns what a register holds") {
  nk::FakeI2cBus bus;
  bus.set_register(0x48, 0x00, {0x19, 0x80, 0x33});
  CHECK_EQ(hex(bus.read_register(0x48, 0x00, 3)), "19 80 33");
  CHECK_EQ(hex(bus.read_register(0x48, 0x00, 2)), "19 80");
  bus.write_register(0x48, 0x01, Bytes{0x60, 0xA0});
  CHECK_EQ(hex(bus.read_register(0x48, 0x01, 2)), "60 a0");
}

TEST_CASE("TODO 2: bytes that the chip does not send arrive as ff") {
  nk::FakeI2cBus bus;
  bus.set_register(0x48, 0x00, {0x19, 0x80});
  CHECK_EQ(hex(bus.read_register(0x48, 0x00, 4)), "19 80 ff ff");
  CHECK_EQ(hex(bus.read_register(0x48, 0x09, 2)), "ff ff");
}

TEST_CASE("TODO 2: the fake bus reports a missing chip like the real one") {
  nk::FakeI2cBus bus;
  bus.set_register(0x48, 0x00, {0x19, 0x80});
  const std::string error_for_missing_chip = error_of([&] { bus.read_register(0x49, 0x00, 2); }).code;
  CHECK_EQ(error_for_missing_chip, "ENXIO");
  if (error_of([&] { bus.read_register(0x49, 0x00, 2); }).code != "ENXIO") {
    fail("the second question to 0x49 got an answer: asking must not create a chip");
  }
}

// ---- TODO 3 ------------------------------------------------------------------------------

// Notes how the sensor uses the bus.
class NotingBus : public nk::I2cBus {
 public:
  Bytes read_register(std::uint8_t addr, std::uint8_t reg, std::size_t n) override {
    ++reads;
    if (addr != 0x4B) fail("Tmp102(bus, 0x4b) asked another chip: use addr_");
    if (reg != 0x00) fail("the temperature is in register 0, not in register " + std::to_string(reg));
    if (n != 2) fail("the temperature has 2 bytes, and you asked for " + std::to_string(n));
    return {0x19, 0x00};
  }
  void write_register(std::uint8_t, std::uint8_t, nk::ByteView) override {
    fail("read() must not write to the chip");
  }
  int reads = 0;
};

TEST_CASE("TODO 3: Tmp102 asks its chip for the 2 bytes of register 0 (needs TODO 1)") {
  NotingBus bus;
  nk::Tmp102 sensor(bus, 0x4B);
  CHECK_EQ(sensor.read().value, 25.0);
  sensor.read();
  const int questions_after_two_readings = bus.reads;
  CHECK_EQ(questions_after_two_readings, 2);
}

TEST_CASE("TODO 3: Tmp102 labels the value, and lets errors through (needs TODO 1 and 2)") {
  nk::FakeI2cBus bus;
  bus.set_register(0x48, 0x00, {0xFF, 0xF0});
  nk::Tmp102 sensor(bus);
  const std::int64_t before = nk::unix_ms_now();
  const nk::Reading r = sensor.read();
  CHECK_EQ(r.metric, "temperature");
  CHECK_EQ(r.value, -0.0625);
  CHECK_EQ(r.unit, "C");
  if (r.unix_ms < before || r.unix_ms > before + 60'000) fail("unix_ms is not the time of the reading");
  nk::Tmp102 missing(bus, 0x4A);
  const std::string error_for_missing_sensor = error_of([&] { missing.read(); }).code;
  CHECK_EQ(error_for_missing_sensor, "ENXIO");
}

// ---- TODO 4 ------------------------------------------------------------------------------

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

TEST_CASE("TODO 4: CpuTempSensor turns thousandths into degrees") {
  const nk::Reading r = cpu_reading("48312\n");
  CHECK_EQ(r.metric, "cpu_temperature");
  CHECK_EQ(r.value, 48.312);
  CHECK_EQ(r.unit, "C");
  CHECK(r.unix_ms > 1'600'000'000'000);   // some time after September 2020
  CHECK_EQ(cpu_reading("-1500\n").value, -1.5);
}

TEST_CASE("TODO 4: only the characters that were read belong to the number") {
  sevens_behind = true;
  std::string got = "a ParseError";
  try {
    got = nktest::show(cpu_reading("21500").value);   // no newline at the end this time
  } catch (const nk::ParseError&) {
  }
  sevens_behind = false;
  if (got != "21.5") fail("the text '21500' gave " + got + ", expected 21.5. Where does your number end?");
}

TEST_CASE("TODO 4: text that is not one whole number is a ParseError") {
  CHECK_THROWS(cpu_reading("hot\n"), nk::ParseError);
  CHECK_THROWS(cpu_reading(""), nk::ParseError);
  CHECK_THROWS(cpu_reading("48.212\n"), nk::ParseError);   // as cputemp in module 01
  CHECK_THROWS(cpu_reading("48312 C\n"), nk::ParseError);
  CHECK_THROWS(nk::CpuTempSensor("/no/such/file").read(), std::system_error);
}

// ---- TODO 5 ------------------------------------------------------------------------------

TEST_CASE("TODO 5: the first simulated reading is the base, then the wave goes up") {
  nk::SimulatedSensor sensor(20.0, 5.0);
  const nk::Reading r = sensor.read();
  CHECK_EQ(r.metric, "temperature");
  CHECK_EQ(r.value, 20.0);
  CHECK_EQ(r.unit, "C");
  const std::int64_t before = nk::unix_ms_now();
  const nk::Reading second = sensor.read();
  if (second.value <= 20.0) fail("the second reading should be a little above the base");
  if (second.unix_ms < before || second.unix_ms > before + 60'000) fail("unix_ms is not the time of the reading");
}

// The sine of 30 degrees is one half, so step 5 of 60 is half the swing above the base.
TEST_CASE("TODO 5: the wave is a sine, and each sensor counts its own steps") {
  nk::SimulatedSensor one(20.0, 5.0), other(50.0, 2.0);
  for (int step = 0; step < 5; ++step) one.read();
  for (int step = 0; step < 35; ++step) other.read();
  const double step_5 = one.read().value, step_35 = other.read().value;
  if (std::abs(step_5 - 22.5) > 0.001) fail("step 5 was " + nktest::show(step_5) + ", expected 22.5 (base 20, swing 5)");
  if (std::abs(step_35 - 49.0) > 0.001) {
    fail("step 35 of a second sensor was " + nktest::show(step_35) + ", expected 49 (base 50, swing 2)");
  }
  const double step_6 = one.read().value;
  if (std::abs(step_6 - 22.9389) > 0.001) {
    fail("step 6 was " + nktest::show(step_6) + ", expected 22.9389: did the other sensor move this one?");
  }
}

TEST_CASE("TODO 5: the wave has its top at step 15, its bottom at 45, and starts again at 60") {
  nk::SimulatedSensor sensor(20.0, 5.0);
  for (int step = 0; step < 120; ++step) {
    const double value = sensor.read().value;
    double expected = 0;
    if (step % 60 == 0) expected = 20.0;
    else if (step % 60 == 15) expected = 25.0;
    else if (step % 60 == 45) expected = 15.0;
    else continue;
    if (std::abs(value - expected) > 0.001) {
      fail("step " + std::to_string(step) + " was " + nktest::show(value) + ", expected " +
           nktest::show(expected) + " (base 20, swing 5)");
    }
  }
  CHECK_EQ(nk::SimulatedSensor(20.0, 5.0).read().value, 20.0);   // each sensor has its own step
}

TEST_CASE("TODO 1, 2, 3 and 5: open_bench() brings your classes together") {
  ::setenv("NK_SIM", "1", 1);
  nk::Bench bench = nk::open_bench();
  CHECK(bench.simulated);
  CHECK_EQ(bench.temperature->read().value, 21.0);
  CHECK_EQ(nk::Tmp102(*bench.bus).read().value, 21.0);
}

// ---- TODO 6 to 8 -------------------------------------------------------------------------

TEST_CASE("TODO 6+7: read_register returns the bytes that the chip sent") {
  nk::LinuxI2cBus bus = fresh_bus();
  CHECK_EQ(hex(bus.read_register(0x48, 0x00, 2)), "a0 a1");
  CHECK_EQ(hex(bus.read_register(0x48, 0x00, 5)), "a0 a1 a2 a3 a4");
}

TEST_CASE("TODO 6+7: a read is one transaction: write the register number, then read") {
  nk::LinuxI2cBus bus = fresh_bus();
  bus.read_register(0x48, 0x03, 2);
  const int number_of_transactions = transactions;
  CHECK_EQ(number_of_transactions, 1);
  const std::size_t messages_in_transaction = seen.size();
  CHECK_EQ(messages_in_transaction, 2u);
  const unsigned flags_of_first_message = seen[0].flags;
  CHECK_EQ(flags_of_first_message, 0u);
  const std::string bytes_of_first_message = hex(seen[0].sent);
  CHECK_EQ(bytes_of_first_message, "03");
  const unsigned flags_of_second_message = seen[1].flags;
  CHECK_EQ(flags_of_second_message, static_cast<unsigned>(I2C_M_RD));
}

TEST_CASE("TODO 6+7: a missing chip is ENXIO, although the Pi says EREMOTEIO") {
  nk::LinuxI2cBus bus = fresh_bus();
  const Caught missing = error_of([&] { bus.read_register(0x1C, 0x00, 1); });
  const std::string error_for_missing_chip = missing.code;
  CHECK_EQ(error_for_missing_chip, "ENXIO");
  if (missing.text.find("I2C device 0x1c") == std::string::npos) {
    fail("the error should name the chip, 'I2C device 0x1c', and says: " + missing.text);
  }
}

TEST_CASE("TODO 6+7: other errors keep their own code") {
  nk::LinuxI2cBus bus = fresh_bus();
  failure = ETIMEDOUT;
  const std::string error_for_stuck_wire = error_of([&] { bus.read_register(0x48, 0x00, 2); }).code;
  CHECK_EQ(error_for_stuck_wire, "ETIMEDOUT");
  failure = EIO;
  const std::string error_for_disturbed_bus = error_of([&] { bus.read_register(0x48, 0x00, 2); }).code;
  CHECK_EQ(error_for_disturbed_bus, "EIO");
}

TEST_CASE("TODO 6+7: a transaction that broke off is an error, not a reading") {
  nk::LinuxI2cBus bus = fresh_bus();
  left_out = 1;   // the kernel says 1, and you gave it 2 messages: nobody has filled your buffer
  const std::string error_for_half_a_transaction = error_of([&] { bus.read_register(0x48, 0x00, 2); }).code;
  CHECK_EQ(error_for_half_a_transaction, "EIO");
}

TEST_CASE("TODO 6+8: a write is one message: register number, then the data") {
  nk::LinuxI2cBus bus = fresh_bus();
  bus.write_register(0x48, 0x01, Bytes{0x60, 0xA0});
  const int number_of_transactions = transactions;
  CHECK_EQ(number_of_transactions, 1);
  const std::size_t number_of_messages = seen.size();
  CHECK_EQ(number_of_messages, 1u);
  CHECK_EQ(seen[0].flags, 0u);
  const std::string bytes_on_the_wire = hex(seen[0].sent);
  CHECK_EQ(bytes_on_the_wire, "01 60 a0");
  const std::string error_for_missing_chip = error_of([&] { bus.write_register(0x1C, 0x00, Bytes{1}); }).code;
  CHECK_EQ(error_for_missing_chip, "ENXIO");
  left_out = 1;
  const std::string error_for_nothing_sent = error_of([&] { bus.write_register(0x48, 0x01, Bytes{0x60, 0xA0}); }).code;
  CHECK_EQ(error_for_nothing_sent, "EIO");
}

static std::string answer_to(const std::function<void()>& action) {
  try {
    action();
  } catch (const std::invalid_argument&) {
    return "std::invalid_argument";
  } catch (const std::exception& e) {
    return e.what();
  }
  return "no exception";
}

TEST_CASE("TODO 7+8: 8192 bytes are allowed, and more are refused before anything is made or sent") {
  nk::LinuxI2cBus bus = fresh_bus();
  CHECK_EQ(bus.read_register(0x48, 0x00, 8192).size(), 8192u);
  bus.write_register(0x48, 0x00, Bytes(8191));   // and one byte for the register number
  transactions = 0;
  for (const std::size_t n : {std::size_t{8193}, std::size_t{70'000}, std::numeric_limits<std::size_t>::max()}) {
    const std::string answer = answer_to([&] { bus.read_register(0x48, 0x00, n); });
    if (answer != "std::invalid_argument") {
      fail("a read of " + std::to_string(n) + " bytes gave '" + answer +
           "', expected std::invalid_argument. Check n before you make the buffer");
    }
  }
  for (const std::size_t n : {std::size_t{8192}, std::size_t{70'000}}) {
    const std::string answer = answer_to([&] { bus.write_register(0x48, 0x00, Bytes(n)); });
    if (answer != "std::invalid_argument") {
      fail("a write of " + std::to_string(n) + " bytes gave '" + answer +
           "', expected std::invalid_argument. The register number needs a place too");
    }
  }
  CHECK_EQ(transactions, 0);
}

TEST_MAIN()
