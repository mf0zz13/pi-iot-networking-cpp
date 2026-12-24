// Lesson 2 — is the Pi's side of the bus ready? Checks the software before you blame a wire.
//   bus_check [DEVICE]
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>

#include <cerrno>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  const std::string path = argc > 1 ? argv[1] : "/dev/i2c-1";

  const nk::UniqueFd bus(::open(path.c_str(), O_RDWR | O_CLOEXEC));
  if (!bus) {
    const int error = errno;   // keep it: printing may change errno
    std::cout << path << ": " << std::strerror(error) << "\n";
    if (error == ENOENT) std::cout << "  -> I2C is switched off. See lesson 2, step 4.\n";
    if (error == EACCES) std::cout << "  -> your user is not in the group i2c. Type: groups\n";
    return 1;
  }

  unsigned long abilities = 0;   // one bit for each thing the bus hardware can do
  if (::ioctl(bus.get(), I2C_FUNCS, &abilities) < 0) {
    std::cout << path << " is not an I2C bus: " << std::strerror(errno) << "\n";
    return 1;
  }
  const bool transactions = (abilities & I2C_FUNC_I2C) != 0;
  std::cout << path << " is open. Transactions: " << (transactions ? "yes" : "NO") << "\n";
  return transactions ? 0 : 1;
}
