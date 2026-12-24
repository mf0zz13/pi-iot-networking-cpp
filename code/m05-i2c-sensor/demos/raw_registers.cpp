// Lesson 3 — read two registers of the TMP102, and show the bytes exactly as they arrive.
//   raw_registers [DEVICE]
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>

#include <cstdint>
#include <exception>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

void show_register(int bus, std::uint8_t number, const std::string& name) {
  std::uint8_t question[1] = {number};   // the register we want
  std::uint8_t answer[2] = {};           // room for what the chip sends back

  i2c_msg messages[2] = {};              // {} sets every field to zero
  messages[0].addr = 0x48;
  messages[0].flags = 0;                 // 0 = write: the bytes go from the Pi to the chip
  messages[0].len = 1;
  messages[0].buf = question;
  messages[1].addr = 0x48;
  messages[1].flags = I2C_M_RD;          // read: the bytes come from the chip
  messages[1].len = 2;
  messages[1].buf = answer;

  i2c_rdwr_ioctl_data transaction{messages, 2};   // both messages, one transaction
  if (::ioctl(bus, I2C_RDWR, &transaction) < 0) nk::throw_errno("read register " + name);

  std::cout << name << "\n" << nk::hexdump(answer);
}

int main(int argc, char** argv) {
  try {
    const std::string path = argc > 1 ? argv[1] : "/dev/i2c-1";
    const nk::UniqueFd bus(::open(path.c_str(), O_RDWR | O_CLOEXEC));
    if (!bus) nk::throw_errno("open " + path);
    show_register(bus.get(), 0x00, "temperature");
    show_register(bus.get(), 0x01, "configuration");
  } catch (const std::exception& problem) {
    std::cerr << "error: " << problem.what() << "\n";
    return 1;
  }
}
