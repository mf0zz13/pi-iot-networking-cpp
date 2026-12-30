// cputemp: read the Pi's own temperature sensor, print it, and append it to a log.
//   cputemp [SAMPLES [LOGFILE [SENSOR]]]
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <charconv>  // std::from_chars
#include <cstring>
#include <iostream>
#include <string>

// Prints "cputemp: NAME: reason" on standard error.
void complain(const std::string& name, int error) {
  std::cerr << "cputemp: " << name << ": " << std::strerror(error) << "\n";
}

// Turns the whole text into a number. False if there is anything else in it.
bool whole_number(const std::string& text, long& number) {
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, number);
  return result.ec == std::errc{} && result.ptr == end;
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
  close(fd);  // we only read, so a failure here loses nothing
  if (got < 0) {
    complain(path, error);
    return false;
  }
  std::string text(buffer, static_cast<std::size_t>(got));  // the bytes we got, no more
  const bool maybe_cut = text.size() == sizeof buffer;       // full: there may be more behind it
  if (!text.empty() && text.back() == '\n') text.pop_back();
  if (maybe_cut || !whole_number(text, millidegrees)) {
    std::cerr << "cputemp: " << path << ": not a whole number\n";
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
  const int write_error = errno;
  const int closed = close(fd);  // a write that failed late can show up here
  const int close_error = errno;
  if (put < 0) {
    complain(path, write_error);
    return false;
  }
  if (static_cast<std::size_t>(put) != line.size()) {
    std::cerr << "cputemp: " << path << ": line was cut short\n";
    return false;
  }
  if (closed < 0) {
    complain(path, close_error);
    return false;
  }
  return true;
}

int main(int argc, char** argv) {
  long samples = 1;
  const bool count_ok = argc < 2 || whole_number(argv[1], samples);
  const std::string log_path = argc > 2 ? argv[2] : "";
  const std::string sensor = argc > 3 ? argv[3] : "/sys/class/thermal/thermal_zone0/temp";
  if (!count_ok || samples < 1 || argc > 4) {
    std::cerr << "usage: cputemp [SAMPLES [LOGFILE [SENSOR]]]\n";
    return 2;
  }

  for (long i = 1;; ++i) {
    long millidegrees = 0;
    if (!read_millidegrees(sensor, millidegrees)) return 1;
    std::cout << "sample " << i << ": " << millidegrees / 1000.0 << " C" << std::endl;
    if (!std::cout) {
      std::cerr << "cputemp: cannot write to standard output\n";
      return 1;
    }
    if (!log_path.empty()) {
      const std::string line = std::to_string(i) + "," + std::to_string(millidegrees) + "\n";
      if (!append_line(log_path, line)) return 1;
    }
    if (i == samples) return 0;  // no pause after the last one
    sleep(1);                    // seconds
  }
}
