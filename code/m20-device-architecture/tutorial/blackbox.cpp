// A temperature recorder that you can kill at any moment.
//   blackbox FILE [SECONDS_BETWEEN_READINGS [READINGS_PER_WRITE]]        default: 2 and 15
//
// green   everything is on the card          button   write now
// yellow  some readings are only in memory    Ctrl-C   write, then stop
// red     the last write failed
#include <fcntl.h>
#include <sys/epoll.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/event_loop.hpp"
#include "nk/signals.hpp"
#include "nk/timer.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;

std::uint32_t crc32(nk::ByteView data) {
  std::uint32_t crc = 0xFFFFFFFF;
  for (const std::uint8_t byte : data) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit) crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320 : crc >> 1;
  }
  return ~crc;
}

// "21.5" becomes "037bad9e 21.5\n": eight hex digits, a space, the text.
std::string seal(std::string_view text) {
  char checksum[16];
  std::snprintf(checksum, sizeof checksum, "%08x ", static_cast<unsigned>(crc32(nk::as_bytes(text))));
  return checksum + std::string(text) + "\n";
}

// The text of a line (without its \n), or nullopt if the line is not what seal() wrote.
std::optional<std::string> unseal(std::string_view line) {
  if (line.size() < 9) return std::nullopt;
  const std::string_view text = line.substr(9);
  if (seal(text) != std::string(line) + "\n") return std::nullopt;
  return std::string(text);
}

enum class Storage { Saved, Waiting, Failed };
enum class StorageEvent { Measured, WriteOk, WriteFailed };

Storage next(Storage state, StorageEvent event) {
  switch (event) {
    case StorageEvent::Measured: return state == Storage::Failed ? Storage::Failed : Storage::Waiting;
    case StorageEvent::WriteOk: return Storage::Saved;
    case StorageEvent::WriteFailed: return Storage::Failed;
  }
  return state;
}

class BlackBox {
 public:
  BlackBox(nk::Bench& bench, const std::string& path, int batch)
      : bench_(bench), path_(path), batch_(batch),
        fd_(::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644)) {
    if (!fd_) nk::throw_errno("open " + path);
    recover();
    show();
  }

  void measure() {
    const nk::Reading reading = bench_.temperature->read();
    waiting_ += seal(std::to_string(reading.unix_ms) + " " + std::to_string(reading.value));
    ++waiting_count_;
    handle(StorageEvent::Measured);
    if (waiting_count_ >= batch_) save();
  }

  void save() {
    if (waiting_.empty()) return;
    const ssize_t put = ::write(fd_.get(), waiting_.data(), waiting_.size());
    if (put != static_cast<ssize_t>(waiting_.size()) || ::fsync(fd_.get()) < 0) {
      std::perror("blackbox: write");
      // A part may have been written. Cut it off, so that the next try starts on a clean line.
      if (::ftruncate(fd_.get(), good_size_) < 0) std::perror("blackbox: ftruncate");
      return handle(StorageEvent::WriteFailed);
    }
    good_size_ += put;
    std::cout << "saved " << waiting_count_ << " readings, " << good_size_ << " bytes in the file" << std::endl;
    waiting_.clear();
    waiting_count_ = 0;
    handle(StorageEvent::WriteOk);
  }

 private:
  // Counts the good lines and cuts off everything behind the last one.
  void recover() {
    std::ifstream file(path_, std::ios::binary);
    const std::string data(std::istreambuf_iterator<char>(file), {});
    std::string_view rest = data;
    int lines = 0;
    std::string last = "none";
    while (true) {
      const auto newline = rest.find('\n');
      if (newline == std::string_view::npos) break;   // no newline: the writer did not finish
      const auto text = unseal(rest.substr(0, newline));
      if (!text) break;
      last = *text;
      ++lines;
      rest.remove_prefix(newline + 1);
    }
    good_size_ = static_cast<off_t>(data.size() - rest.size());
    std::cout << lines << " good lines, last: " << last << "\n";
    if (rest.empty()) return;
    std::cout << "cutting off " << rest.size() << " damaged bytes" << std::endl;
    if (::ftruncate(fd_.get(), good_size_) < 0) nk::throw_errno("ftruncate " + path_);
    if (::fsync(fd_.get()) < 0) nk::throw_errno("fsync " + path_);
  }

  void handle(StorageEvent event) {
    const Storage before = state_;
    state_ = next(state_, event);
    if (state_ != before) show();
  }

  void show() {
    bench_.green->set(state_ == Storage::Saved);
    bench_.yellow->set(state_ == Storage::Waiting);
    bench_.red->set(state_ == Storage::Failed);
  }

  nk::Bench& bench_;
  std::string path_;
  int batch_;
  nk::UniqueFd fd_;
  off_t good_size_ = 0;       // everything before this byte is known to be good
  std::string waiting_;       // sealed lines that exist only in memory
  int waiting_count_ = 0;
  Storage state_ = Storage::Saved;
};

int main(int argc, char** argv) {
  if (argc < 2 || argc > 4) {
    std::cerr << "usage: blackbox FILE [SECONDS_BETWEEN_READINGS [READINGS_PER_WRITE]]\n";
    return 2;
  }
  try {
    const std::chrono::seconds interval(argc > 2 ? std::stoi(argv[2]) : 2);
    const int batch = argc > 3 ? std::stoi(argv[3]) : 15;
    nk::SignalFd signals({SIGINT, SIGTERM});
    nk::Bench bench = nk::open_bench();
    BlackBox box(bench, argv[1], batch);

    nk::EventLoop loop;
    nk::TimerFd clock;
    clock.arm(interval, interval);
    loop.add(clock.fd(), EPOLLIN, [&](std::uint32_t) {
      clock.acknowledge();
      box.measure();
    });
    loop.add(bench.button->fd(), EPOLLIN, [&](std::uint32_t) {
      while (const auto event = bench.button->read_event()) {
        if (event->pressed) box.save();
      }
    });
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      signals.read_signal();
      box.save();
      loop.stop();
    });
    loop.run();
  } catch (const std::exception& problem) {
    std::cerr << "blackbox: " << problem.what() << "\n";
    return 1;
  }
}
