// Prints the kernel's list of neighbours: which IP address has which MAC address.
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>

int main() {
  std::ifstream table("/proc/net/arp");
  std::string line;
  std::getline(table, line);   // the first line holds the column titles

  int count = 0;
  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string ip, type, flags, mac, mask, interface;
    columns >> ip >> type >> flags >> mac >> mask >> interface;

    std::cout << std::left << std::setw(17) << ip;
    if (flags == "0x0") {
      std::cout << "asked on " << interface << ", nobody answered\n";
    } else {
      std::cout << mac << "  on " << interface << "\n";
    }
    ++count;
  }
  if (count == 0) std::cout << "no neighbours known yet: ping one\n";
}
