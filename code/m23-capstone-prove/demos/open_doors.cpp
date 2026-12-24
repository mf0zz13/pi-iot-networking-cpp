// Which ports of this machine wait for visitors, and who can reach them?
// The answer is in /proc/net: the same tables that ss reads.
#include <fstream>
#include <iomanip>
#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <utility>

struct Table {
  const char* file;
  const char* name;
  const char* waiting;    // state 0A = LISTEN; UDP has no states, unconnected sockets show 07
  std::size_t digits;     // of an address in hex
};

int main() {
  const Table tables[] = {{"/proc/net/tcp", "tcp", "0A", 8},
                          {"/proc/net/tcp6", "tcp", "0A", 32},
                          {"/proc/net/udp", "udp", "07", 8},
                          {"/proc/net/udp6", "udp", "07", 32}};
  int open = 0;
  std::set<std::pair<std::string, unsigned long>> inside;
  for (const Table& table : tables) {
    std::ifstream file(table.file);
    std::string line;
    std::getline(file, line);                       // the titles
    while (std::getline(file, line)) {
      std::istringstream columns(line);
      std::string slot, local, remote, state;
      columns >> slot >> local >> remote >> state;
      if (state != table.waiting) continue;
      const std::string address = local.substr(0, table.digits);
      const unsigned long port = std::stoul(local.substr(table.digits + 1), nullptr, 16);
      // 127.x.x.x is stored backwards (module 06), so the 7F stands at the end. ::1 likewise.
      const bool loopback = table.digits == 8 ? address.ends_with("7F")
                                              : address == "00000000000000000000000001000000" ||
                                                address.ends_with("FFFF00000100007F");
      if (loopback) {
        inside.insert({table.name, port});
        continue;
      }
      ++open;
      std::cout << table.name << std::setw(7) << port << "   open to the network"
                << (table.digits == 32 ? ", IPv6" : "") << "\n";
    }
  }
  for (const auto& [name, port] : inside) std::cout << name << std::setw(7) << port << "   only for this machine\n";
  std::cout << open << " open doors. For each of them: who opened it, and who needs it?\n";
}
