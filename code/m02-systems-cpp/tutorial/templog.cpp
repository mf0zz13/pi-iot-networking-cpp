// templog: read the Pi's temperature once a second and, if asked, append each reading to a log.
//   templog [SAMPLES [LOGFILE [SENSOR]]]
#include <fcntl.h>
#include <unistd.h>
#include <array>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "repeat.hpp"

// ---- step 1: a file that closes itself ----------------------------------------

class OpenFile {
 public:
  OpenFile(const std::string& path, int flags) : fd_(open(path.c_str(), flags, 0644)) {
    if (fd_ < 0) throw std::system_error(errno, std::generic_category(), "open " + path);
  }
  ~OpenFile() { close(fd_); }
  OpenFile(const OpenFile&) = delete;
  OpenFile& operator=(const OpenFile&) = delete;

  int fd() const { return fd_; }

 private:
  int fd_;
};

std::string read_text(const std::string& path) {
  const OpenFile file(path, O_RDONLY);
  std::array<char, 64> buffer{};
  const ssize_t got = read(file.fd(), buffer.data(), buffer.size());
  if (got < 0) throw std::system_error(errno, std::generic_category(), "read " + path);
  return std::string(buffer.data(), static_cast<std::size_t>(got));
}

// ---- step 2: text that may not be a number ------------------------------------

std::optional<int> parse_int(std::string_view text) {
  if (!text.empty() && text.back() == '\n') text.remove_suffix(1);
  int value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

// ---- step 4: a recorder that owns its log -------------------------------------

void write_all(int fd, std::string_view text) {
  while (!text.empty()) {
    const ssize_t put = write(fd, text.data(), text.size());
    if (put < 0) throw std::system_error(errno, std::generic_category(), "write");
    text.remove_prefix(static_cast<std::size_t>(put));
  }
}

class Recorder {
 public:
  // An empty `log` means: only show the readings on the screen.
  Recorder(std::string sensor_path, std::unique_ptr<OpenFile> log)
      : sensor_path_(std::move(sensor_path)), log_(std::move(log)) {}

  void sample() {
    const std::optional<int> millidegrees = parse_int(read_text(sensor_path_));
    if (!millidegrees) {
      std::cout << "unreadable value, skipped" << std::endl;
      return;
    }
    const auto since_start = std::chrono::steady_clock::now() - start_;
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(since_start).count();
    std::cout << ms << " ms: " << *millidegrees / 1000.0 << " C" << std::endl;
    if (log_) {
      write_all(log_->fd(), std::to_string(ms) + "," + std::to_string(*millidegrees) + "\n");
    }
  }

 private:
  std::string sensor_path_;
  std::unique_ptr<OpenFile> log_;
  std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
};

// ---- steps 3 and 5: run it on a schedule, and report failure in one place ------

int main(int argc, char** argv) {
  using namespace std::chrono_literals;
  const std::optional<int> samples = argc > 1 ? parse_int(argv[1]) : 5;
  if (argc > 4 || !samples || *samples < 1) {
    std::cerr << "usage: templog [SAMPLES [LOGFILE [SENSOR]]]\n";
    return 2;
  }
  const std::string log_path = argc > 2 ? argv[2] : "";
  const std::string sensor = argc > 3 ? argv[3] : "/sys/class/thermal/thermal_zone0/temp";

  try {
    std::unique_ptr<OpenFile> log;
    if (!log_path.empty()) {
      log = std::make_unique<OpenFile>(log_path, O_WRONLY | O_CREAT | O_APPEND);
    }
    Recorder recorder(sensor, std::move(log));
    pace::repeat(*samples, 1s, [&recorder](int) {
      recorder.sample();
      return true;
    });
  } catch (const std::system_error& e) {
    std::cerr << "templog: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
