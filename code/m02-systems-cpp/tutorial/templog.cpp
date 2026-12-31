// templog: read the Pi's temperature once a second and, if asked, append each reading to a log.
//   templog [SAMPLES [LOGFILE [SENSOR]]]
#include <fcntl.h>
#include <unistd.h>
#include <array>
#include <cerrno>
#include <chrono>
#include <iostream>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "numbers.hpp"
#include "repeat.hpp"

// ---- step 1: a file that closes itself ----------------------------------------

class OpenFile {
 public:
  OpenFile(const std::string& path, int flags) : fd_(open(path.c_str(), flags, 0644)) {
    if (fd_ < 0) {
      const int error = errno;  // save it before the text is built
      throw std::system_error(error, std::generic_category(), "open " + path);
    }
  }
  ~OpenFile() {
    if (fd_ >= 0) close(fd_);
  }
  OpenFile(const OpenFile&) = delete;
  OpenFile& operator=(const OpenFile&) = delete;

  int fd() const { return fd_; }

  // ---- step 5: closes now and reports a failure, which the destructor cannot do
  void finish() {
    const int old = std::exchange(fd_, -1);  // whatever close() says, the number is gone
    if (close(old) < 0) throw std::system_error(errno, std::generic_category(), "close log");
  }

 private:
  int fd_;
};

std::string read_text(const std::string& path) {
  const OpenFile file(path, O_RDONLY);
  std::array<char, 64> buffer{};
  const ssize_t got = read(file.fd(), buffer.data(), buffer.size());
  if (got < 0) throw std::system_error(errno, std::generic_category(), "read sensor");
  const std::size_t size = static_cast<std::size_t>(got);
  if (size == buffer.size()) throw std::runtime_error(path + ": too long for a sensor");
  return std::string(buffer.data(), size);
}

// ---- step 4: a recorder that owns its log -------------------------------------

void write_all(int fd, std::string_view text) {
  while (!text.empty()) {
    const ssize_t put = write(fd, text.data(), text.size());
    if (put < 0) throw std::system_error(errno, std::generic_category(), "write log");
    text.remove_prefix(static_cast<std::size_t>(put));
  }
}

class Recorder {
 public:
  // An empty `log` means: only show the readings on the screen.
  Recorder(const std::string& sensor_path, std::unique_ptr<OpenFile> log)
      : sensor_path_(sensor_path), log_(std::move(log)) {}

  void sample() {
    const std::string text = read_text(sensor_path_);
    const auto since_start = std::chrono::steady_clock::now() - start_;
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(since_start).count();
    const auto millidegrees = numbers::parse(numbers::trim(text));
    if (millidegrees) {
      std::cout << ms << " ms: " << *millidegrees / 1000.0 << " C" << std::endl;
    } else {
      std::cout << ms << " ms: unreadable value, skipped" << std::endl;
    }
    if (!std::cout) throw std::runtime_error("cannot write to standard output");
    if (log_ && millidegrees) {
      write_all(log_->fd(), std::to_string(ms) + "," + std::to_string(*millidegrees) + "\n");
    }
  }

  // Step 5. Closes the log. Call it after the last sample, to hear of a late failure.
  void finish() {
    if (log_) log_->finish();
  }

 private:
  std::string sensor_path_;
  std::unique_ptr<OpenFile> log_;
  std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
};

// ---- steps 3 to 5: run it on a schedule, and report failure in one place ------

int main(int argc, char** argv) {
  using namespace std::chrono_literals;
  const std::optional<std::int32_t> samples = argc > 1 ? numbers::parse(argv[1]) : 5;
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
    recorder.finish();
  } catch (const std::exception& e) {
    std::cerr << "templog: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
