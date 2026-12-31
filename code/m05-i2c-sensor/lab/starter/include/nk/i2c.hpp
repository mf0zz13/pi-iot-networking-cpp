// M05 — talking to chips on the I2C bus.
#pragma once
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>

#include <algorithm>
#include <cerrno>
#include <cstddef>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <string>
#include <utility>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

namespace detail {

// "I2C device 0x48": the address as it stands in datasheets and in the output of i2cdetect.
inline std::string device_name(std::uint8_t addr) {
  const char* const digits = "0123456789abcdef";
  return std::string("I2C device 0x") + digits[addr >> 4] + digits[addr & 0xF];
}

}  // namespace detail

// Most I2C chips look like a small table of numbered registers.
// If no chip answers at `addr`, both functions throw std::system_error with code ENXIO.
struct I2cBus {
  virtual ~I2cBus() = default;
  virtual Bytes read_register(std::uint8_t addr, std::uint8_t reg, std::size_t n) = 0;
  virtual void write_register(std::uint8_t addr, std::uint8_t reg, ByteView data) = 0;
};

class LinuxI2cBus : public I2cBus {
 public:
  explicit LinuxI2cBus(const std::string& path = "/dev/i2c-1") {
    const std::string what = "open " + path;   // before the call: making a text may change errno
    fd_.reset(::open(path.c_str(), O_RDWR | O_CLOEXEC));
    if (!fd_) throw_errno(what);
  }

  Bytes read_register(std::uint8_t addr, std::uint8_t reg, std::size_t n) override {
    // TODO 7: refuse an n above longest_message with check_length, before anything else.
    // Then make room for n bytes, and send two messages in ONE transaction:
    //   first  write one byte, the register number `reg`
    //   then   read n bytes (flag I2C_M_RD) into your buffer
    // message() below fills in one i2c_msg, and transfer() hands all of them to the kernel.
    (void)addr, (void)reg, (void)n;   // only silences "unused parameter"; delete it
    throw std::logic_error("TODO 7: LinuxI2cBus::read_register");
  }

  void write_register(std::uint8_t addr, std::uint8_t reg, ByteView data) override {
    // TODO 8: send ONE write message: the register number first, then all bytes of `data`.
    // The register number needs one of the longest_message bytes, so check data.size() first.
    (void)addr, (void)reg, (void)data;
    throw std::logic_error("TODO 8: LinuxI2cBus::write_register");
  }

 private:
  static constexpr std::size_t longest_message = 8192;   // the kernel takes no more

  // Ask this before you make a buffer: a wrong length may be larger than the memory.
  static void check_length(std::size_t length, std::size_t longest) {
    if (length > longest) throw std::invalid_argument("I2C message too long");
  }

  static i2c_msg message(std::uint8_t addr, unsigned flags, std::uint8_t* buffer, std::size_t length) {
    check_length(length, longest_message);   // the 16-bit field below would cut a big number
    i2c_msg m{};
    m.addr = addr;
    m.flags = static_cast<std::uint16_t>(flags);
    m.len = static_cast<std::uint16_t>(length);
    m.buf = buffer;
    return m;
  }

  void transfer(i2c_msg* messages, unsigned count, std::uint8_t addr) {
    // TODO 6: give all messages to the kernel with one ioctl(…, I2C_RDWR, …). It returns how many
    // of them were carried out. All `count` of them: done. Fewer: set errno to EIO, because the
    // kernel gives no reason. A negative result: errno has the reason. In both cases throw with
    // throw_errno. Make the text detail::device_name(addr) before the call.
    // "Nobody acknowledged the address" is EREMOTEIO on the Pi and ENXIO on many other
    // machines. Always report ENXIO, so callers have only one case to handle. Every other
    // error code stays as it is.
    (void)messages, (void)count, (void)addr;
    throw std::logic_error("TODO 6: LinuxI2cBus::transfer");
  }

  UniqueFd fd_;
};

// A bus in memory. A device exists as soon as one of its registers has been set.
class FakeI2cBus : public I2cBus {
 public:
  void set_register(std::uint8_t addr, std::uint8_t reg, Bytes value) {
    devices_[addr][reg] = std::move(value);
  }

  Bytes read_register(std::uint8_t addr, std::uint8_t reg, std::size_t n) override {
    // TODO 2: return exactly n bytes of register `reg`. device(addr) gives you the chip's
    // registers, and throws ENXIO if there is no such chip.
    // Our rule for the pretend chip: a byte that it does not have is 0xFF, like a wire that
    // nobody pulls. That is all n bytes if the register was never set, or the missing ones at
    // the end if it holds fewer than n. A real chip may answer something else.
    (void)addr, (void)reg, (void)n;
    throw std::logic_error("TODO 2: FakeI2cBus::read_register");
  }

  void write_register(std::uint8_t addr, std::uint8_t reg, ByteView data) override {
    device(addr)[reg] = Bytes(data.begin(), data.end());
  }

 private:
  std::map<std::uint8_t, Bytes>& device(std::uint8_t addr) {
    const auto found = devices_.find(addr);
    if (found == devices_.end()) {
      const std::string what = detail::device_name(addr);
      errno = ENXIO;
      throw_errno(what);
    }
    return found->second;
  }

  std::map<std::uint8_t, std::map<std::uint8_t, Bytes>> devices_;   // address → register → value
};

}  // namespace nk
