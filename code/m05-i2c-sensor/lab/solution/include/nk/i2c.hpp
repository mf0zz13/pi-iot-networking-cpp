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
    check_length(n, longest_message);
    Bytes result(n);
    // Two messages: "I want register `reg`", then "now send me n bytes". They must travel as
    // ONE transaction, or another program could talk to the chip in between and
    // select a different register.
    i2c_msg messages[2] = {message(addr, 0, &reg, 1), message(addr, I2C_M_RD, result.data(), n)};
    transfer(messages, 2, addr);
    return result;
  }

  void write_register(std::uint8_t addr, std::uint8_t reg, ByteView data) override {
    check_length(data.size(), longest_message - 1);        // one byte is for the register number
    Bytes out = ByteWriter().u8(reg).bytes(data).take();   // register number first, then the data
    i2c_msg only = message(addr, 0, out.data(), out.size());
    transfer(&only, 1, addr);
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
    const std::string what = detail::device_name(addr);   // before the call, as above
    i2c_rdwr_ioctl_data request{messages, count};
    const int done = ::ioctl(fd_.get(), I2C_RDWR, &request);   // how many messages were carried out
    if (done == static_cast<int>(count)) return;
    if (done >= 0) {
      errno = EIO;   // only a part of them. The kernel gives no reason, so we choose one
    } else if (errno == EREMOTEIO) {
      // "Nobody acknowledged the address" is EREMOTEIO on the Pi and ENXIO on many other
      // machines. Always report ENXIO, so callers have only one case to handle.
      errno = ENXIO;
    }
    throw_errno(what);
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
    const std::map<std::uint8_t, Bytes>& registers = device(addr);
    // Our rule for the pretend chip: a byte that it does not have is 0xFF, like a wire that
    // nobody pulls. A real chip may answer something else.
    Bytes result(n, 0xFF);
    const auto found = registers.find(reg);
    if (found != registers.end()) {
      std::copy_n(found->second.begin(), std::min(n, found->second.size()), result.begin());
    }
    return result;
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
