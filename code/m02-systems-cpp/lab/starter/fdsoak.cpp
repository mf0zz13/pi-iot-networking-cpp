// fdsoak: read the Pi's temperature many times, opening the sensor anew for every reading.
//   fdsoak [READINGS [SENSOR]]
// It uses YOUR nk/error.hpp and nk/unique_fd.hpp. If UniqueFd forgets to close, this program
// runs out of descriptors. There is nothing to change in this file.
#include <fcntl.h>
#include <unistd.h>
#include <array>
#include <charconv>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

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

// The whole text must be one number, and at least 1. Otherwise: nothing.
std::optional<int> parse_count(std::string_view text) {
  int value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end || value < 1) return std::nullopt;
  return value;
}

int main(int argc, char** argv) {
  const std::optional<int> readings = argc > 1 ? parse_count(argv[1]) : 5000;
  const std::string path = argc > 2 ? argv[2] : "/sys/class/thermal/thermal_zone0/temp";
  if (argc > 3 || !readings) {
    std::cerr << "usage: fdsoak [READINGS [SENSOR]]\n";
    return 2;
  }
  try {
    for (int done = 0; done < *readings; ++done) {
      const nk::UniqueFd sensor = open_sensor(path);
      const std::string text = read_text(sensor.get());
      if (done == 0 || done == *readings - 1) {
        std::cout << "reading " << done + 1 << " on descriptor " << sensor.get() << ": " << text
                  << std::flush;
        if (!std::cout) throw std::runtime_error("cannot write to standard output");
      }
    }
  } catch (const std::exception& e) {
    std::cerr << "fdsoak: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
