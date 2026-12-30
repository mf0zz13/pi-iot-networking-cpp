// Many small frames lie on the table. Who clears it, and how often?
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>

#include "nk/bytes.hpp"

constexpr std::size_t frame_size = 31;   // one telemetry frame

// Takes every frame off the table at once: all that lies behind it moves up.
std::uint64_t clear_every_time(nk::Bytes table) {
  std::uint64_t moved = 0;
  while (table.size() >= frame_size) {
    table.erase(table.begin(), table.begin() + frame_size);
    moved += table.size();
  }
  return moved;
}

// Only remembers how far it has come, and clears the table once at the end.
std::uint64_t clear_once(nk::Bytes table) {
  std::size_t consumed = 0;
  while (table.size() - consumed >= frame_size) consumed += frame_size;
  table.erase(table.begin(), table.begin() + static_cast<std::ptrdiff_t>(consumed));
  return table.size();
}

void measure(const char* name, std::uint64_t (*work)(nk::Bytes), std::size_t frames) {
  using Clock = std::chrono::steady_clock;
  const nk::Bytes table(frames * frame_size + 5);   // and 5 bytes of a frame that is not finished
  const auto start = Clock::now();
  const std::uint64_t moved = work(table);
  const std::chrono::duration<double, std::milli> time = Clock::now() - start;
  std::cout << "  " << name << std::setw(12) << moved << " bytes moved, " << std::fixed
            << std::setprecision(1) << std::setw(7) << time.count() << " ms\n";
}

int main() {
  for (const std::size_t frames : {60, 1000, 4000, 16000}) {
    std::cout << frames << " frames\n";
    measure("clear every time", clear_every_time, frames);
    measure("clear once      ", clear_once, frames);
  }
}
