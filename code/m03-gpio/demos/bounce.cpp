// A model of a bouncing button. No hardware: the contact's changes are invented, the rule is real.
//   bounce MILLISECONDS   debounce with this time; 0 reports every change
#include <charconv>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string_view>
#include <vector>

using namespace std::chrono_literals;
using std::chrono::microseconds;

struct Change {
  microseconds at;
  bool closed;  // true: the two pieces of metal touch
};

double in_ms(microseconds t) { return static_cast<double>(t.count()) / 1000.0; }

// The rule: every change starts the waiting time again. Only when the contact has been quiet for
// the whole time is its level looked at, and reported if it is not the one we reported last.
// The list is complete, so we may look at the next change. After the last one it stays quiet.
std::vector<Change> debounce(const std::vector<Change>& raw, microseconds quiet) {
  std::vector<Change> reported;
  bool last = false;  // the button starts open
  for (std::size_t i = 0; i < raw.size(); ++i) {
    const bool disturbed = i + 1 < raw.size() && raw[i + 1].at - raw[i].at < quiet;
    if (disturbed || raw[i].closed == last) continue;
    last = raw[i].closed;
    reported.push_back({raw[i].at + quiet, last});
  }
  return reported;
}

// The whole text must be a number of milliseconds, at most one minute. Otherwise: nothing.
std::optional<std::uint32_t> parse_ms(std::string_view text) {
  std::uint32_t value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end || value > 60'000) return std::nullopt;
  return value;
}

int main(int argc, char** argv) {
  const std::optional<std::uint32_t> ms = argc == 2 ? parse_ms(argv[1]) : std::nullopt;
  if (!ms) {
    std::cerr << "usage: bounce MILLISECONDS   from 0 to 60000\n";
    return 2;
  }
  // One press of 90 ms by a finger. The contact bounces when it closes and when it opens.
  const std::vector<Change> raw{{0us, true},       {300us, false},    {500us, true},
                                {1900us, false},   {3200us, true},    {90'000us, false},
                                {90'200us, true},  {91'000us, false}};
  const std::vector<Change> reported = debounce(raw, std::chrono::milliseconds(*ms));
  std::cout << raw.size() << " changes on the wire, " << reported.size() << " reported\n"
            << std::fixed << std::setprecision(1);
  for (const Change& change : reported) {
    std::cout << std::setw(8) << in_ms(change.at) << " ms  "
              << (change.closed ? "pressed" : "released") << "\n";
  }
  return 0;
}
