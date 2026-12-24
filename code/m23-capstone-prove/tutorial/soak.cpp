// Watches one program for a day and writes a line of numbers at every interval.
//   sudo soak PROCESS PAGE_PORT SPOOL_FILE EVERY_S OUT.csv
//   sudo soak sentinel 8080 /var/lib/sentinel/readings.spool 60 soak.csv
// sudo, because the kernel shows the descriptors of a process only to its owner and to root.
#include <sys/epoll.h>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>

#include "nk/event_loop.hpp"
#include "nk/http.hpp"
#include "nk/json.hpp"
#include "nk/sensor.hpp"
#include "nk/signals.hpp"
#include "nk/timer.hpp"

namespace fs = std::filesystem;
using namespace std::chrono_literals;

// The process with this name, or nullopt. Every folder in /proc with a number is a process.
std::optional<int> find_process(const std::string& name) {
  for (const auto& entry : fs::directory_iterator("/proc")) {
    const std::string folder = entry.path().filename();
    if (folder.find_first_not_of("0123456789") != std::string::npos) continue;
    std::string running;
    std::getline(std::ifstream(entry.path() / "comm"), running);
    if (running == name) return std::stoi(folder);
  }
  return std::nullopt;
}

// Memory in KiB that is really in use: VmRSS in /proc/PID/status, as in module 09.
std::string memory_kb(int pid) {
  std::ifstream status("/proc/" + std::to_string(pid) + "/status");
  for (std::string word; status >> word;) {
    if (word == "VmRSS:" && status >> word) return word;
  }
  return "-";
}

// Every open descriptor is one entry in /proc/PID/fd.
std::string descriptors(int pid) {
  std::error_code failed;
  int count = 0;
  for (fs::directory_iterator it("/proc/" + std::to_string(pid) + "/fd", failed), end; !failed && it != end;
       it.increment(failed)) {
    ++count;
  }
  return failed ? "-" : std::to_string(count);
}

// What the device says about itself, as "waiting,delivered,dropped,uptime_s".
std::string device_says(std::uint16_t port) {
  try {
    const nk::Url url{"http", "127.0.0.1", port, "/api/status"};
    const auto facts = nk::parse_flat_json(nk::http_get(url, 3s).body);
    return facts.at("waiting") + "," + facts.at("delivered") + "," + facts.at("dropped") + "," +
           facts.at("uptime_s");
  } catch (const std::exception&) {
    return "-,-,-,-";                       // no answer is a result, too
  }
}

std::string cpu_temperature() {
  try {
    std::ostringstream text;
    text << nk::CpuTempSensor().read().value;
    return text.str();
  } catch (const std::exception&) {
    return "-";
  }
}

std::string file_size(const std::string& path) {
  std::error_code failed;
  const auto size = fs::file_size(path, failed);
  return failed ? "-" : std::to_string(size);
}

const char* const kTitles =
    "time_s,pid,memory_kb,descriptors,cpu_c,spool_bytes,waiting,delivered,dropped,uptime_s";

std::string sample(const std::string& process, std::uint16_t port, const std::string& spool) {
  std::ostringstream line;
  line << std::time(nullptr) << ",";
  if (const auto pid = find_process(process)) {
    line << *pid << "," << memory_kb(*pid) << "," << descriptors(*pid) << ",";
  } else {
    line << "-,-,-,";
  }
  line << cpu_temperature() << "," << file_size(spool) << "," << device_says(port);
  return line.str();
}

int main(int argc, char** argv) {
  if (argc != 6) {
    std::cerr << "usage: soak PROCESS PAGE_PORT SPOOL_FILE EVERY_S OUT.csv\n";
    return 2;
  }
  try {
    const std::string process = argv[1], spool = argv[3], path = argv[5];
    const auto port = static_cast<std::uint16_t>(std::stoi(argv[2]));
    const std::chrono::seconds every(std::stoi(argv[4]));

    nk::SignalFd signals({SIGINT, SIGTERM});
    const bool is_new = !fs::exists(path);
    std::ofstream file(path, std::ios::app);     // after a power cut we go on in the same file
    if (!file) throw std::runtime_error("cannot write " + path);
    if (is_new) file << kTitles << std::endl;
    std::cout << kTitles << std::endl;

    nk::EventLoop loop;
    nk::TimerFd timer;
    loop.add(timer.fd(), EPOLLIN, [&](std::uint32_t) {
      timer.acknowledge();
      const std::string line = sample(process, port, spool);
      file << line << std::endl;                 // endl hands the line to the kernel at once
      std::cout << line << std::endl;
    });
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      if (signals.read_signal()) loop.stop();
    });
    timer.arm(0ms, every);
    loop.run();
    return 0;
  } catch (const std::exception& problem) {
    std::cerr << "soak: " << problem.what() << "\n";
    return 1;
  }
}
