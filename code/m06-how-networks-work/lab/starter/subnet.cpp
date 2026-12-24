// A small subnet calculator on top of your header.
// usage: lab_subnet NETWORK/PREFIX [ADDRESS]
#include <iostream>

#include "nk/ipv4.hpp"

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: lab_subnet NETWORK/PREFIX [ADDRESS]\n";
    return 2;
  }
  const auto net = nk::Cidr::parse(argv[1]);
  if (!net) {
    std::cerr << "not a subnet: " << argv[1] << "\n";
    return 2;
  }
  std::cout << "network    " << net->to_string() << "\n"
            << "mask       " << nk::Ipv4Addr{net->mask()}.to_string() << "\n"
            << "broadcast  " << net->broadcast().to_string() << "\n"
            << "hosts      " << net->usable_hosts() << "\n";
  if (argc > 2) {
    const auto address = nk::Ipv4Addr::parse(argv[2]);
    if (!address) {
      std::cerr << "not an address: " << argv[2] << "\n";
      return 2;
    }
    std::cout << address->to_string() << (net->contains(*address) ? " is inside\n" : " is outside\n");
  }
}
