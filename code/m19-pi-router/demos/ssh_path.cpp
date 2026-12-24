// Which interface carries your SSH session? Find out BEFORE you change a network setting.
// No sudo: SSH leaves its addresses in the environment of your shell, and sudo removes them.
#include <arpa/inet.h>
#include <ifaddrs.h>
#include <netinet/in.h>

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <sstream>
#include <string>

#include "nk/error.hpp"

// The name of the interface that has this IPv4 address, or "" if none has it.
std::string interface_with(const std::string& address) {
  ifaddrs* raw = nullptr;
  if (::getifaddrs(&raw) < 0) nk::throw_errno("getifaddrs");
  const std::unique_ptr<ifaddrs, void (*)(ifaddrs*)> list(raw, ::freeifaddrs);
  for (const ifaddrs* entry = list.get(); entry != nullptr; entry = entry->ifa_next) {
    if (entry->ifa_addr == nullptr || entry->ifa_addr->sa_family != AF_INET) continue;
    char text[INET_ADDRSTRLEN];
    const auto* v4 = reinterpret_cast<const sockaddr_in*>(entry->ifa_addr);
    ::inet_ntop(AF_INET, &v4->sin_addr, text, sizeof text);
    if (address == text) return entry->ifa_name;
  }
  return "";
}

int main() {
  try {
    int forwarding = 0;
    std::ifstream("/proc/sys/net/ipv4/ip_forward") >> forwarding;
    std::cout << "forwarding: " << (forwarding ? "on" : "off") << "\n";

    // "client-address client-port our-address our-port"
    const char* connection = std::getenv("SSH_CONNECTION");
    if (connection == nullptr) {
      std::cout << "ssh: no session (or started with sudo)\n";
      return 1;
    }
    std::istringstream fields(connection);
    std::string client, client_port, ours;
    fields >> client >> client_port >> ours;

    const std::string name = interface_with(ours);
    if (name.empty()) {
      std::cout << "ssh: from " << client << " to " << ours << ", not an IPv4 address of an interface here\n";
      return 1;
    }
    std::cout << "ssh: from " << client << " through " << name << "\n"
              << "do not touch " << name << " in this session\n";
  } catch (const std::system_error& problem) {
    std::cerr << "ssh_path: " << problem.what() << "\n";
    return 1;
  }
}
