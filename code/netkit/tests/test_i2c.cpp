#include "nk/i2c.hpp"

#include <cstdarg>

#include "nktest.hpp"

using nk::Bytes;

// This ioctl() replaces the one in the C library and plays a chip at address 0x48.
static unsigned long last_command;
static unsigned message_count;
static Bytes written;
extern "C" int ioctl(int, unsigned long command, ...) noexcept {
  va_list args;
  va_start(args, command);
  const auto* request = va_arg(args, const i2c_rdwr_ioctl_data*);
  va_end(args);
  last_command = command;
  message_count = request->nmsgs;
  const i2c_msg& first = request->msgs[0];
  if (first.addr != 0x48) {
    errno = EREMOTEIO;
    return -1;
  }
  written.assign(first.buf, first.buf + first.len);
  if (request->nmsgs == 2 && request->msgs[1].flags == I2C_M_RD && request->msgs[1].addr == 0x48) {
    for (int i = 0; i < request->msgs[1].len; ++i) request->msgs[1].buf[i] = static_cast<std::uint8_t>(0xA0 + i);
  }
  return static_cast<int>(request->nmsgs);
}

static int error_code(const std::function<void()>& action) {
  try {
    action();
  } catch (const std::system_error& e) {
    return e.code().value();
  }
  return 0;
}

TEST_CASE("LinuxI2cBus reads in one combined transaction") {
  nk::LinuxI2cBus bus("/dev/null");
  CHECK(bus.read_register(0x48, 3, 2) == (Bytes{0xA0, 0xA1}));
  CHECK_EQ(last_command, static_cast<unsigned long>(I2C_RDWR));
  CHECK_EQ(message_count, 2u);
  CHECK(written == Bytes{3});
}

TEST_CASE("LinuxI2cBus writes register and data in one message") {
  nk::LinuxI2cBus bus("/dev/null");
  bus.write_register(0x48, 1, Bytes{0x60, 0xA0});
  CHECK_EQ(message_count, 1u);
  CHECK(written == (Bytes{1, 0x60, 0xA0}));
  CHECK_THROWS(bus.read_register(0x48, 0, 70'000), std::invalid_argument);
}

TEST_CASE("a missing chip is ENXIO on the real and on the fake bus") {
  nk::LinuxI2cBus real("/dev/null");
  nk::FakeI2cBus fake;
  CHECK_EQ(error_code([&] { real.read_register(0x10, 0, 1); }), ENXIO);
  CHECK_EQ(error_code([&] { fake.read_register(0x10, 0, 1); }), ENXIO);
  CHECK_EQ(error_code([&] { fake.write_register(0x10, 0, Bytes{1}); }), ENXIO);
  CHECK_THROWS(nk::LinuxI2cBus("/dev/no-such-bus"), std::system_error);
}

TEST_CASE("FakeI2cBus stores registers") {
  nk::FakeI2cBus bus;
  bus.set_register(0x48, 0, {0x19, 0x80, 0x33});
  CHECK(bus.read_register(0x48, 0, 2) == (Bytes{0x19, 0x80}));
  CHECK(bus.read_register(0x48, 0, 4) == (Bytes{0x19, 0x80, 0x33, 0xFF}));
  CHECK(bus.read_register(0x48, 9, 1) == Bytes{0xFF});
  bus.write_register(0x48, 1, Bytes{0x60});
  CHECK(bus.read_register(0x48, 1, 1) == Bytes{0x60});
}

TEST_MAIN()
