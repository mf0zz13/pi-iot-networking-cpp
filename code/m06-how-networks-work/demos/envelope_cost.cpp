// What does a reading of 11 bytes cost on the wire? The frame sizes come from a recording.
//   envelope_cost [READINGS PER DAY]     without an argument: one per minute
#include <charconv>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <vector>

struct Way {
  std::string_view name;
  std::vector<int> frames;   // the size of each frame, in bytes, for one reading
};

int main(int argc, char** argv) {
  int per_day = 24 * 60;
  if (argc > 1) {
    const std::string_view text = argv[1];
    const auto result = std::from_chars(text.data(), text.data() + text.size(), per_day);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || per_day < 1) {
      std::cerr << "usage: envelope_cost [READINGS PER DAY]\n";
      return 2;
    }
  }

  const std::vector<Way> ways{
      {"TCP, a new conversation each", {74, 74, 66, 77, 66, 66, 66, 66}},
      {"TCP, one that stays open", {77, 66}},
      {"UDP", {53}},
  };
  std::cout << "one reading: 11 bytes          frames  bytes   KB per day\n";
  for (const Way& way : ways) {
    int bytes = 0;
    for (const int size : way.frames) bytes += size;
    std::cout << std::left << std::setw(31) << way.name << std::right << std::setw(6) << way.frames.size()
              << std::setw(7) << bytes << std::setw(13) << std::fixed << std::setprecision(1)
              << static_cast<double>(bytes) * per_day / 1000 << "\n";
  }
}
