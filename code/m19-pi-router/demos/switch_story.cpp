// A switch with four connectors, played with five frames. It starts knowing nothing.
#include <iostream>
#include <map>
#include <string>
#include <vector>

#include "nk/packet.hpp"

struct Arrival {
  int connector;          // where the frame came in
  const char* from;       // the names stand for the MAC addresses below
  const char* to;
};

int main() {
  const std::map<std::string, nk::MacAddr> mac{
      {"pi", *nk::MacAddr::parse("dc:a6:32:4b:07:1e")},
      {"laptop", *nk::MacAddr::parse("a4:c3:f0:5d:88:21")},
      {"router", *nk::MacAddr::parse("3c:84:6a:10:22:01")},
      {"everybody", *nk::MacAddr::parse("ff:ff:ff:ff:ff:ff")},
  };
  const std::vector<Arrival> arrivals{
      {1, "pi", "laptop"},      // nobody knows yet where the laptop is
      {2, "laptop", "pi"},      // the answer
      {1, "pi", "laptop"},      // the same as the first
      {3, "router", "everybody"},
      {4, "laptop", "router"},  // somebody has moved the laptop's cable
  };

  std::map<nk::MacAddr, int> table;   // who was last heard on which connector
  for (const Arrival& frame : arrivals) {
    std::cout << frame.from << " > " << frame.to << ", in at " << frame.connector << ": ";

    table[mac.at(frame.from)] = frame.connector;   // learn from the SENDER

    const auto known = table.find(mac.at(frame.to));   // decide by the RECEIVER
    if (known != table.end()) {
      std::cout << "out at " << known->second << " only\n";
      continue;
    }
    std::cout << "out at";
    for (int connector = 1; connector <= 4; ++connector) {
      if (connector != frame.connector) std::cout << " " << connector;
    }
    std::cout << " (don't know)\n";
  }
  std::cout << "the laptop is at connector " << table.at(mac.at("laptop")) << "\n";
}
