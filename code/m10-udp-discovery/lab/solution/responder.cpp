// Makes this Pi findable: answers "who is there?" and announces itself at the start and at
// every press of the button.
//   lab_responder [NAME [SERVICE-PORT [OWN-ADDRESS [QUESTION-PORT]]]]
// default: sentinel 7009 0.0.0.0 7011        OWN-ADDRESS chooses the interface (see lesson 5)
#include <chrono>
#include <cstdint>
#include <iostream>
#include <random>
#include <string>
#include <system_error>
#include <thread>

#include "discovery.hpp"
#include "nk/bench.hpp"
#include "nk/tcp_server.hpp"   // local_port
#include "nk/udp.hpp"

using namespace std::chrono_literals;

// Nobody confirms an announcement, so it goes out three times. All copies have the same id.
void announce(int fd, nk::Bench& bench, const std::string& name, std::uint16_t service_port) {
  const nk::SocketAddress everyone =
      nk::resolve(discovery_group, announcement_port, SOCK_DGRAM).front();
  const nk::Bytes data =
      encode_discovery({DiscoveryKind::Announcement, std::random_device{}(), service_port, name});
  bench.yellow->set(true);
  for (int copy = 0; copy < 3; ++copy) {
    if (copy > 0) std::this_thread::sleep_for(60ms);
    nk::udp_send(fd, everyone, data);
  }
  bench.yellow->set(false);
  std::cout << "announced " << name << std::endl;
}

int main(int argc, char** argv) {
  try {
    const std::string name = argc > 1 ? argv[1] : "sentinel";
    const auto service_port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 7009);
    const std::string own_address = argc > 3 ? argv[3] : "0.0.0.0";
    const auto port = static_cast<std::uint16_t>(argc > 4 ? std::stoi(argv[4]) : question_port);

    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd fd = nk::udp_bind(port, "0.0.0.0");
    nk::join_multicast(fd.get(), discovery_group, own_address);
    std::cout << name << " answers on port " << nk::local_port(fd.get()) << std::endl;
    announce(fd.get(), bench, name, service_port);
    bench.green->set(true);

    while (true) {
      // Two things to watch, one thread: listen for 100 ms, then look at the button.
      try {
        if (const auto question = nk::udp_receive(fd.get(), 100ms)) {
          if (const auto answer = answer_to(question->data, name, service_port)) {
            nk::udp_send(fd.get(), question->from, *answer);
            std::cout << "answered " << question->from.to_string() << std::endl;
          }
        }
        const auto event = bench.button->read_event();
        if (event && event->pressed) announce(fd.get(), bench, name, service_port);
        bench.red->set(false);
      } catch (const std::system_error& problem) {
        // For example "Network is unreachable" while the cable is out. The device stays alive.
        bench.yellow->set(false);
        bench.red->set(true);
        std::cout << "network trouble: " << problem.what() << std::endl;
      }
    }
  } catch (const std::exception& problem) {
    std::cerr << "responder: " << problem.what() << "\n";
    return 1;
  }
}
