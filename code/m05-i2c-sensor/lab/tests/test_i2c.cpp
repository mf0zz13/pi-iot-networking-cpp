// Tests for nk/i2c.hpp. No hardware needed: a pretend kernel answers the ioctl() calls.
#include "nk/i2c.hpp"

#include <cstdarg>
#include <functional>
#include <string>

#include "nktest.hpp"

using nk::Bytes;

// This ioctl() replaces the one in the C library. It plays a chip at address 0x48 that answers
// every read with a0 a1 a2 …, and it remembers what your code asked for.
struct Message {
  unsigned address, flags;
  Bytes sent;   // for a write: the bytes that went to the chip
};
static int calls = 0;
static int failure = 0;   // if not 0: every call fails with this errno
static std::vector<Message> seen;

extern "C" int ioctl(int, unsigned long command, ...) noexcept {
  va_list args;
  va_start(args, command);
  const auto* request = va_arg(args, const i2c_rdwr_ioctl_data*);
  va_end(args);
  ++calls;
  if (command != I2C_RDWR) {
    errno = ENOTTY;
    return -1;
  }
  if (failure != 0) {
    errno = failure;
    return -1;
  }
  for (unsigned i = 0; i < request->nmsgs; ++i) {
    const i2c_msg& m = request->msgs[i];
    if (m.addr != 0x48) {
      errno = EREMOTEIO;   // what the Pi's driver reports when nobody answers
      return -1;
    }
    Message copy{m.addr, m.flags, {}};
    if ((m.flags & I2C_M_RD) != 0) {
      for (unsigned b = 0; b < m.len; ++b) m.buf[b] = static_cast<std::uint8_t>(0xA0 + b);
    } else {
      copy.sent.assign(m.buf, m.buf + m.len);
    }
    seen.push_back(copy);
  }
  return static_cast<int>(request->nmsgs);
}

static nk::LinuxI2cBus fresh_bus() {
  calls = 0;
  failure = 0;
  seen.clear();
  return nk::LinuxI2cBus("/dev/null");   // any file will do, because ioctl() is ours
}

static std::string hex(nk::ByteView bytes) {
  const char* const digits = "0123456789abcdef";
  std::string out;
  for (const std::uint8_t b : bytes) {
    if (!out.empty()) out += ' ';
    out += digits[b >> 4];
    out += digits[b & 0xF];
  }
  return out;
}

// The errno inside the std::system_error that `action` throws, as a readable name.
static std::string error_of(const std::function<void()>& action) {
  try {
    action();
  } catch (const std::system_error& e) {
    switch (e.code().value()) {
      case ENXIO: return "ENXIO";
      case EREMOTEIO: return "EREMOTEIO";
      case ETIMEDOUT: return "ETIMEDOUT";
      default: return e.what();
    }
  }
  return "no std::system_error";
}

TEST_CASE("TODO 1+3: read_register returns the bytes that the chip sent") {
  nk::LinuxI2cBus bus = fresh_bus();
  CHECK_EQ(hex(bus.read_register(0x48, 0x00, 2)), "a0 a1");
  CHECK_EQ(hex(bus.read_register(0x48, 0x00, 5)), "a0 a1 a2 a3 a4");
}

TEST_CASE("TODO 1+3: a read is one transaction: write the register number, then read") {
  nk::LinuxI2cBus bus = fresh_bus();
  bus.read_register(0x48, 0x03, 2);
  const int number_of_transactions = calls;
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

TEST_CASE("TODO 2+3: a write is one message: register number, then the data") {
  nk::LinuxI2cBus bus = fresh_bus();
  bus.write_register(0x48, 0x01, Bytes{0x60, 0xA0});
  const std::size_t number_of_messages = seen.size();
  CHECK_EQ(number_of_messages, 1u);
  CHECK_EQ(seen[0].flags, 0u);
  const std::string bytes_on_the_wire = hex(seen[0].sent);
  CHECK_EQ(bytes_on_the_wire, "01 60 a0");
}

TEST_CASE("TODO 3: a missing chip is ENXIO, although the Pi says EREMOTEIO") {
  nk::LinuxI2cBus bus = fresh_bus();
  CHECK_EQ(error_of([&] { bus.read_register(0x10, 0x00, 1); }), "ENXIO");
  CHECK_EQ(error_of([&] { bus.write_register(0x10, 0x00, Bytes{1}); }), "ENXIO");
}

TEST_CASE("TODO 3: other errors keep their own code") {
  nk::LinuxI2cBus bus = fresh_bus();
  failure = ETIMEDOUT;
  CHECK_EQ(error_of([&] { bus.read_register(0x48, 0x00, 2); }), "ETIMEDOUT");
}

TEST_CASE("TODO 1+2: too long for the kernel is refused before the bus is used") {
  nk::LinuxI2cBus bus = fresh_bus();
  CHECK_THROWS(bus.read_register(0x48, 0x00, 70'000), std::invalid_argument);
  CHECK_THROWS(bus.write_register(0x48, 0x00, Bytes(70'000)), std::invalid_argument);
  CHECK_EQ(calls, 0);
}

TEST_CASE("TODO 4: the fake bus returns what a register holds") {
  nk::FakeI2cBus bus;
  bus.set_register(0x48, 0x00, {0x19, 0x80, 0x33});
  CHECK_EQ(hex(bus.read_register(0x48, 0x00, 3)), "19 80 33");
  CHECK_EQ(hex(bus.read_register(0x48, 0x00, 2)), "19 80");
  bus.write_register(0x48, 0x01, Bytes{0x60, 0xA0});
  CHECK_EQ(hex(bus.read_register(0x48, 0x01, 2)), "60 a0");
}

TEST_CASE("TODO 4: bytes that the chip does not send arrive as ff") {
  nk::FakeI2cBus bus;
  bus.set_register(0x48, 0x00, {0x19, 0x80});
  CHECK_EQ(hex(bus.read_register(0x48, 0x00, 4)), "19 80 ff ff");
  CHECK_EQ(hex(bus.read_register(0x48, 0x09, 2)), "ff ff");
}

TEST_CASE("TODO 4: the fake bus reports a missing chip like the real one") {
  nk::FakeI2cBus bus;
  bus.set_register(0x48, 0x00, {0x19, 0x80});
  CHECK_EQ(error_of([&] { bus.read_register(0x49, 0x00, 2); }), "ENXIO");
}

TEST_MAIN()
