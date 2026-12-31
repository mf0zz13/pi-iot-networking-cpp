// Is the Pi's side of the bus ready? Ask this before you blame a wire. Calls no chip.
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
    if (error == ENOENT) std::cout << "  -> no such bus. Is I2C switched on?\n";
    if (error == EACCES) std::cout << "  -> your user may not open it. Is it in the group i2c?\n";
    return 1;
  }

  unsigned long abilities = 0;   // one bit for each thing that this bus can do
  if (::ioctl(bus.get(), I2C_FUNCS, &abilities) < 0) {
    const int error = errno;
    std::cout << path << ": opened, but it is no I2C bus: " << std::strerror(error) << "\n";
    return 1;
  }
  const bool ready = (abilities & I2C_FUNC_I2C) != 0;
  std::cout << path << ": the Pi's side is " << (ready ? "ready" : "NOT able to do what we need") << "\n";
  return ready ? 0 : 1;
}
