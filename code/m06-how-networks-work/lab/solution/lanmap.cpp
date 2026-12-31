// A map of your own network, on top of your header.
//   lab_lanmap NETWORK/PREFIX --hosts    print every host address, one per line
//   lab_lanmap NETWORK/PREFIX            print the neighbours the kernel knows in that network
// Only for a network that is yours. It takes private networks from /22 to /30, and refuses the rest:
// public addresses, very large networks, and /31 and /32, where there is no shared network to map.
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

#include "nk/ipv4.hpp"

bool is_private(const nk::Cidr& net) {
  for (const char* text : {"10.0.0.0/8", "172.16.0.0/12", "192.168.0.0/16"}) {
    const auto range = nk::Cidr::parse(text);
    if (range && range->contains(net.network) && range->contains(net.broadcast())) return true;
  }
  return false;
}

void print_hosts(const nk::Cidr& net) {
  // Leaves out the network address and the broadcast address.
  for (std::uint32_t value = net.network.value + 1; value < net.broadcast().value; ++value) {
    std::cout << nk::Ipv4Addr{value}.to_string() << "\n";
  }
}

void print_neighbours(const nk::Cidr& net) {
  std::ifstream table("/proc/net/arp");
  std::string line;
  std::getline(table, line);   // column titles
  int count = 0;
  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string ip, type, flags, mac;
    columns >> ip >> type >> flags >> mac;
    const auto address = nk::Ipv4Addr::parse(ip);
    if (!address || !net.contains(*address) || flags == "0x0") continue;   // 0x0: nobody answered
    std::cout << std::left << std::setw(17) << address->to_string() << mac << "\n";
    ++count;
  }
  std::cout << count << " neighbours in " << net.to_string() << "\n";
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: lab_lanmap NETWORK/PREFIX [--hosts]\n";
    return 2;
  }
  const auto net = nk::Cidr::parse(argv[1]);
  if (!net) {
    std::cerr << "not a subnet: " << argv[1] << "\n";
    return 2;
  }
  if (!is_private(*net) || net->usable_hosts() > 1022 || net->prefix > 30) {
    std::cerr << net->to_string() << " is not a private network from /22 to /30. Map only your own.\n";
    return 1;
  }
  if (argc > 2 && std::string(argv[2]) == "--hosts") print_hosts(*net);
  else print_neighbours(*net);
}
