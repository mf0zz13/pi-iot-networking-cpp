// cputemp: read the Pi's own temperature sensor, print it, and append it to a log.
//   cputemp [SAMPLES [LOGFILE [SENSOR]]]
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <charconv>  // std::from_chars
#include <cstdlib>   // std::atoi
#include <cstring>
#include <iostream>
#include <string>

// Prints "cputemp: NAME: reason" on standard error.
void complain(const std::string& name, int error) {
  std::cerr << "cputemp: " << name << ": " << std::strerror(error) << "\n";
}

// Reads the sensor file once. On success stores thousandths of a degree and returns true.
bool read_millidegrees(const std::string& path, long& millidegrees) {
  const int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) {
    complain(path, errno);
    return false;
  }
  char buffer[32];
  const ssize_t got = read(fd, buffer, sizeof buffer);
  const int error = errno;  // close() below may change errno
  close(fd);
  if (got < 0) {
    complain(path, error);
    return false;
  }
  // The buffer holds `got` characters and no '\0', so give from_chars both ends.
  const auto result = std::from_chars(buffer, buffer + got, millidegrees);
  if (result.ec != std::errc{}) {
    std::cerr << "cputemp: " << path << ": not a number\n";
    return false;
  }
  return true;
}

// Adds one line to the end of the log, creating the file the first time.
bool append_line(const std::string& path, const std::string& line) {
  const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND, 0644);
  if (fd < 0) {
    complain(path, errno);
    return false;
  }
  const ssize_t put = write(fd, line.data(), line.size());
  const int error = errno;
  close(fd);
  if (put < 0) {
    complain(path, error);
    return false;
  }
  if (static_cast<std::size_t>(put) != line.size()) {
    std::cerr << "cputemp: " << path << ": line was cut short\n";
    return false;
  }
  return true;
}

int main(int argc, char** argv) {
  const int samples = argc > 1 ? std::atoi(argv[1]) : 1;
  const std::string log_path = argc > 2 ? argv[2] : "";
  const std::string sensor = argc > 3 ? argv[3] : "/sys/class/thermal/thermal_zone0/temp";
  if (samples < 1 || argc > 4) {
    std::cerr << "usage: cputemp [SAMPLES [LOGFILE [SENSOR]]]\n";
    return 2;
  }

  for (int i = 1; i <= samples; ++i) {
    long millidegrees = 0;
    if (!read_millidegrees(sensor, millidegrees)) return 1;
    std::cout << "sample " << i << ": " << millidegrees / 1000.0 << " C" << std::endl;
    if (!log_path.empty()) {
      const std::string line = std::to_string(i) + "," + std::to_string(millidegrees) + "\n";
      if (!append_line(log_path, line)) return 1;
    }
    if (i < samples) sleep(1);  // seconds
  }
  return 0;
}
