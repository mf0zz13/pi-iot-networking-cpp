// Shows how a router chooses among the routes that fit: the longest prefix wins.
//   which_way ADDRESS...
#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

#include "nk/ipv4.hpp"

struct Direction {
  std::string network;
  std::string way;
};

int main(int argc, char** argv) {
  // The table of a Pi with a cable, Wi-Fi and one special case.
  const std::vector<Direction> table{
      {"0.0.0.0/0", "wlan0, to the home router"},
      {"192.168.1.0/24", "wlan0, directly"},
      {"192.168.50.0/24", "eth0, directly"},
      {"10.0.0.0/8", "eth0, by way of 192.168.50.10"},
      {"10.2.0.0/16", "eth0, by way of 192.168.50.20"},
  };

  for (int i = 1; i < argc; ++i) {
    const auto address = nk::Ipv4Addr::parse(argv[i]);
    if (!address) {
      std::cerr << argv[i] << " is not an IPv4 address\n";
      return 2;
    }
    std::cout << argv[i] << "\n";

    struct Match {
      unsigned prefix;
      const Direction* direction;
    };
    std::vector<Match> matches;
    for (const Direction& direction : table) {
      const auto network = nk::Cidr::parse(direction.network);
      if (network && network->contains(*address)) matches.push_back({network->prefix, &direction});
    }

    // Longest prefix first, so that the winner is on top and we can also see who lost.
    std::sort(matches.begin(), matches.end(),
              [](const Match& a, const Match& b) { return a.prefix > b.prefix; });
    for (std::size_t n = 0; n < matches.size(); ++n) {
      std::cout << (n == 0 ? "  take   " : "  also   ") << matches[n].direction->network << "  "
                << matches[n].direction->way << "\n";
    }
  }
}
