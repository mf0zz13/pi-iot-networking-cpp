// 1000 devices lose the same hub in the same moment. How do they come back?
// Nothing is sent anywhere: this is a simulation, and it is over in an instant.
#include <algorithm>
#include <functional>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <queue>
#include <random>
#include <string>
#include <vector>

constexpr int kDevices = 1000;
constexpr int kHubReturns = 30'000;     // ms: how long the hub is away
constexpr int kHubCapacity = 100;       // new connections it can handle per second
constexpr int kBase = 1'000, kMax = 60'000;   // ms: first and longest delay

using Random = std::mt19937;            // a random number generator from <random>
// How long to wait now, in ms. `earlier` = how many delays this device has had already.
using Policy = std::function<int(int earlier, Random&)>;

int fixed_delay(int, Random&) { return 5'000; }

int doubling(int earlier, Random&) {
  int ceiling = kBase;
  while (earlier-- > 0 && ceiling < kMax) ceiling *= 2;
  return std::min(ceiling, kMax);
}

int doubling_with_jitter(int earlier, Random& random) {
  const int ceiling = doubling(earlier, random);
  return std::uniform_int_distribution(ceiling / 2, ceiling)(random);   // both ends included
}

struct Attempt {
  int time, device, delays;   // delays = how many this device has had, this one included
  bool operator>(const Attempt& other) const {   // earliest first; the device decides a draw
    return time != other.time ? time > other.time : device > other.device;
  }
};

void simulate(const std::string& name, const Policy& delay) {
  Random random(14);   // a fixed seed: the same "random" numbers in every run
  std::priority_queue<Attempt, std::vector<Attempt>, std::greater<>> next;
  // Second 0: everybody loses the hub. That is failure 1, and no delay came before it.
  for (int device = 0; device < kDevices; ++device) next.push({delay(0, random), device, 1});

  std::vector<int> arrivals, served;   // per second, counted from the moment of the failure
  int last_online = 0, total = 0;
  while (!next.empty()) {
    const Attempt now = next.top();
    next.pop();
    const auto second = static_cast<std::size_t>(now.time / 1000);
    if (arrivals.size() <= second) {
      arrivals.resize(second + 1);
      served.resize(second + 1);
    }
    ++arrivals[second];
    ++total;
    if (now.time >= kHubReturns && served[second] < kHubCapacity) {
      ++served[second];
      last_online = now.time;
    } else {   // the hub is away, or has too much to do: try again later
      next.push({now.time + delay(now.delays, random), now.device, now.delays + 1});
    }
  }

  constexpr int hub_seconds = kHubReturns / 1000;
  const auto hub_back = arrivals.begin() + hub_seconds;
  std::cout << "\n" << name << "\n  attempts in the worst second after the hub is back: "
            << *std::max_element(hub_back, arrivals.end()) << "\n  attempts in total: " << total
            << "\n  last device online: " << (last_online - kHubReturns) / 1000
            << " s after the hub came back\n";
  arrivals.resize(std::max<std::size_t>(arrivals.size(), 70));
  for (auto from = hub_seconds; from < 70; from += 5) {   // a picture of the first 40 seconds
    const auto start = arrivals.begin() + from;
    const int five_seconds = std::accumulate(start, start + 5, 0);
    std::cout << "  " << from << " s " << std::setw(5) << five_seconds << " "
              << std::string(static_cast<std::size_t>((five_seconds + 24) / 25), '#') << "\n";
  }
}

int main() {
  simulate("every 5 seconds", fixed_delay);
  simulate("doubling, no jitter", doubling);
  simulate("doubling, with jitter", doubling_with_jitter);
}
