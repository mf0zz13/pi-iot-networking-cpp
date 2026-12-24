// A walking skeleton: every part exists from the first day, but some are only a stand-in. The program
// runs from end to end, and says itself what is still missing.
#include <deque>
#include <iostream>
#include <optional>
#include <set>
#include <string>

#include "nk/sensor.hpp"

// Says once what is missing, and lets the program carry on.
void todo(const std::string& what) {
  static std::set<std::string> told;
  if (told.insert(what).second) std::cout << "  TODO " << what << "\n";
}

struct Outbox {                                   // finished
  std::deque<std::string> waiting;
  void add(std::string reading) { waiting.push_back(std::move(reading)); }
};

struct Uplink {                                   // a stand-in: right shape, no content
  bool send(const std::string&) {
    todo("2: talk to the broker");
    return false;                                 // harmless: "not delivered" loses nothing
  }
};

struct Page {                                     // a stand-in as well
  std::string text(std::size_t) {
    todo("3: the status page");
    return "not built yet";
  }
};

int main() {
  nk::SimulatedSensor sensor;
  Outbox outbox;
  Uplink uplink;
  Page page;
  for (int round = 1; round <= 3; ++round) {
    outbox.add(std::to_string(sensor.read().value));
    while (!outbox.waiting.empty() && uplink.send(outbox.waiting.front())) outbox.waiting.pop_front();
    const std::string text = page.text(outbox.waiting.size());
    std::cout << "round " << round << ": " << outbox.waiting.size() << " waiting, page: " << text << "\n";
  }
}
