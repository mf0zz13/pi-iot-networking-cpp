// Finds devices on the local network.
//   lab_finder find [OWN-ADDRESS]                  asks the group and prints who answered
//   lab_finder ask ADDRESS PORT                    asks one address only
//   lab_finder listen [OWN-ADDRESS]                prints announcements until Ctrl-C
#include <chrono>
#include <cstdint>
#include <iostream>
#include <map>
#include <random>
#include <string>

#include "discovery.hpp"
#include "nk/udp.hpp"

void ask(int fd, const std::string& address, std::uint16_t port) {
  // A random id. The Pi has no clock that survives a power cut, so the time would be a bad
  // choice: after two starts it can be the same.
  const std::uint32_t id = std::random_device{}();
  const nk::SocketAddress to = nk::resolve(address, port, SOCK_DGRAM).front();
  const std::vector<FoundDevice> found = find_devices(fd, to, id);
  for (const FoundDevice& device : found) {
    std::cout << device.name << "  " << device.service.to_string() << "\n";
  }
  std::cout << found.size() << " found\n";
}

void listen(const std::string& own_address) {
  const nk::UniqueFd fd = nk::udp_bind(announcement_port, "0.0.0.0");
  nk::join_multicast(fd.get(), discovery_group, own_address);
  std::cout << "waiting for announcements" << std::endl;
  std::map<std::string, std::uint32_t> last_id;   // per device: the id of its latest announcement
  while (true) {
    const auto datagram = nk::udp_receive(fd.get(), std::chrono::minutes(1));
    if (!datagram) continue;
    try {
      const DiscoveryMessage message = parse_discovery(datagram->data);
      if (message.kind != DiscoveryKind::Announcement) continue;
      const std::string service = with_port(datagram->from, message.service_port).to_string();
      const auto entry = last_id.find(service);
      if (entry != last_id.end() && entry->second == message.id) continue;   // another copy
      if (last_id.size() >= 1000) last_id.clear();   // a limit, in case somebody invents devices
      last_id[service] = message.id;
      std::cout << message.name << " is at " << service << std::endl;
    } catch (const nk::ParseError& problem) {
      std::cout << "ignored a datagram: " << problem.what() << std::endl;
    }
  }
}

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "find";
  try {
    if (mode == "find" && argc <= 3) {
      const nk::UniqueFd fd = nk::udp_socket();
      // Joining also chooses the interface through which our question leaves.
      nk::join_multicast(fd.get(), discovery_group, argc > 2 ? argv[2] : "0.0.0.0");
      ask(fd.get(), discovery_group, question_port);
    } else if (mode == "ask" && argc == 4) {
      const nk::UniqueFd fd = nk::udp_socket();
      ask(fd.get(), argv[2], static_cast<std::uint16_t>(std::stoi(argv[3])));
    } else if (mode == "listen" && argc <= 3) {
      listen(argc > 2 ? argv[2] : "0.0.0.0");
    } else {
      std::cerr << "usage: lab_finder find [OWN] | ask ADDRESS PORT | listen [OWN]\n";
      return 2;
    }
  } catch (const std::exception& problem) {
    std::cerr << "finder: " << problem.what() << "\n";
    return 1;
  }
}
