// How much of the Pi's memory does this program really use? For the demos of lessons 4 and 8.
#pragma once
#include <fstream>
#include <string>

// In KiB. The kernel keeps this number for every process, in the line VmRSS of /proc/PID/status.
inline long memory_in_use() {
  std::ifstream status("/proc/self/status");
  std::string word;
  long kib = 0;
  while (status >> word) {
    if (word == "VmRSS:") {
      status >> kib;
      break;
    }
  }
  return kib;
}
