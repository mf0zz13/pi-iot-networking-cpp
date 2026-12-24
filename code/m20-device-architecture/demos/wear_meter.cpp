// What does one reading cost the SD card? We ask the kernel's own counter of written sectors.
//   wear_meter DIR RECORDS SECONDS_BETWEEN BATCH [nosync]
// BATCH = 1 writes every record at once. BATCH = 6 collects six in memory and writes them together.
// Each write is followed by fsync(), unless you say nosync.
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

// Bytes written to the partition that holds `fd`, by every program, since the Pi started.
std::uint64_t bytes_written(int fd) {
  struct stat info{};
  if (::fstat(fd, &info) < 0) nk::throw_errno("fstat");
  const std::string path = "/sys/dev/block/" + std::to_string(major(info.st_dev)) + ":" +
                           std::to_string(minor(info.st_dev)) + "/stat";
  std::ifstream counters(path);
  std::uint64_t value = 0;
  for (int i = 0; i < 7; ++i) counters >> value;   // the 7th number is "sectors written"
  if (!counters) throw std::runtime_error("no counter in " + path + ": is DIR on the SD card?");
  return value * 512;   // this counter always uses 512-byte sectors
}

int main(int argc, char** argv) {
  if (argc != 5 && argc != 6) {
    std::cerr << "usage: wear_meter DIR RECORDS SECONDS_BETWEEN BATCH [nosync]\n";
    return 2;
  }
  try {
    const std::string path = std::string(argv[1]) + "/wear_meter.log";
    const int records = std::stoi(argv[2]);
    const std::chrono::seconds pause(std::stoi(argv[3]));
    const int batch = std::stoi(argv[4]);
    const bool sync = argc == 5;
    const std::string record(120, 'x');   // about one telemetry message

    const nk::UniqueFd fd(::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0644));
    if (!fd) nk::throw_errno("open " + path);
    if (::fsync(fd.get()) < 0) nk::throw_errno("fsync");
    const std::uint64_t before = bytes_written(fd.get());

    std::string waiting;
    for (int i = 1; i <= records; ++i) {
      waiting += record;
      if (i % batch == 0 || i == records) {
        if (::write(fd.get(), waiting.data(), waiting.size()) != static_cast<ssize_t>(waiting.size())) {
          nk::throw_errno("write");
        }
        if (sync && ::fsync(fd.get()) < 0) nk::throw_errno("fsync");
        waiting.clear();
      }
      std::this_thread::sleep_for(pause);
    }

    const std::uint64_t cost = bytes_written(fd.get()) - before;
    const std::uint64_t payload = record.size() * static_cast<std::uint64_t>(records);
    std::cout << "our data:       " << payload << " bytes\n"
              << "card received:  " << cost << " bytes, " << cost / static_cast<std::uint64_t>(records)
              << " per record\n"
              << "ratio:          " << std::fixed << std::setprecision(1)
              << static_cast<double>(cost) / static_cast<double>(payload) << "\n";
    ::unlink(path.c_str());
  } catch (const std::exception& problem) {
    std::cerr << "wear_meter: " << problem.what() << "\n";
    return 1;
  }
}
