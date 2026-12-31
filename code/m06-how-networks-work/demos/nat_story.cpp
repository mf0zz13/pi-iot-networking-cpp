// Plays the table in a home router. No network needed: it only shows who gets through, and why.
#include <cstdint>
#include <iostream>
#include <map>
#include <string>

struct Endpoint {
  std::string ip;
  std::uint16_t port;
};

class HomeRouter {
 public:
  // A packet leaves the house. The table remembers who sent it.
  void out(const std::string& who, const Endpoint& inside) {
    std::uint16_t port = inside.port;            // keep the port if it is free ...
    while (table_.contains(port) && !same(table_.at(port), inside)) ++port;   // ... or take the next one
    table_[port] = inside;
    std::cout << "out  " << who << " " << inside.ip << ":" << inside.port << "  ->  leaves as " << public_ip_
              << ":" << port << "\n";
  }

  // A packet arrives from the internet for one of our public ports.
  void in(const std::string& who, std::uint16_t port) const {
    std::cout << "in   " << who << " to " << public_ip_ << ":" << port << "  ->  ";
    const auto found = table_.find(port);
    if (found == table_.end()) {
      std::cout << "no entry, thrown away\n";
    } else {
      std::cout << "goes to " << found->second.ip << ":" << found->second.port << "\n";
    }
  }

 private:
  static bool same(const Endpoint& a, const Endpoint& b) { return a.ip == b.ip && a.port == b.port; }

  std::string public_ip_ = "198.51.100.7";
  std::map<std::uint16_t, Endpoint> table_;   // public port -> who is behind it
};

int main() {
  HomeRouter router;
  router.in("the server", 40000);
  router.out("the Pi    ", {"192.168.1.50", 40000});
  router.out("the laptop", {"192.168.1.23", 40000});
  router.in("the server", 40000);
  router.in("the server", 40001);
  router.in("a stranger", 22);
}
