// fdsoak: read the Pi's temperature many times, opening the sensor anew for every reading.
//   fdsoak [READINGS [SENSOR]]
// It uses YOUR nk/error.hpp and nk/unique_fd.hpp. If UniqueFd forgets to close, this program
// runs out of descriptors. There is nothing to change in this file.
#include <fcntl.h>
#include <unistd.h>
#include <array>
#include <cstdlib>
#include <iostream>
#include <string>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd open_sensor(const std::string& path) {
  const std::string what = "open " + path;  // before the call: it may change errno
  nk::UniqueFd fd(open(path.c_str(), O_RDONLY));
  if (!fd) nk::throw_errno(what);
  return fd;  // ownership leaves with the return value
}

std::string read_text(int fd) {  // a plain int: this function only borrows the descriptor
  std::array<char, 64> buffer{};
  const ssize_t got = read(fd, buffer.data(), buffer.size());
  if (got < 0) nk::throw_errno("read");
  return std::string(buffer.data(), static_cast<std::size_t>(got));
}

int main(int argc, char** argv) {
  const int readings = argc > 1 ? std::atoi(argv[1]) : 5000;
  const std::string path = argc > 2 ? argv[2] : "/sys/class/thermal/thermal_zone0/temp";
  if (readings < 1) {
    std::cerr << "usage: fdsoak [READINGS [SENSOR]]\n";
    return 2;
  }
  try {
    for (int i = 1; i <= readings; ++i) {
      const nk::UniqueFd sensor = open_sensor(path);
      const std::string text = read_text(sensor.get());
      if (i == 1 || i == readings) {
        std::cout << "reading " << i << " on descriptor " << sensor.get() << ": " << text;
      }
    }
  } catch (const std::exception& e) {
    std::cerr << "fdsoak: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
