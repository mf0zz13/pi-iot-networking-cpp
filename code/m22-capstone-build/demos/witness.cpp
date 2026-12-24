// Watches a device from the outside, through its status page, and judges what it has seen.
//   witness HOST PORT SECONDS
// Prints a line whenever something changes that a person should know. Exit code 0 = no complaint.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>

#include "nk/http.hpp"
#include "nk/json.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "usage: witness HOST PORT SECONDS\n";
    return 2;
  }
  const nk::Url url{"http", argv[1], static_cast<std::uint16_t>(std::stoi(argv[2])), "/api/status"};
  const auto start = Clock::now();
  const auto end = start + std::chrono::seconds(std::stoi(argv[3]));

  std::string last_state;
  long first_delivered = -1, delivered = 0, dropped = 0, last_uptime = 0, most_waiting = 0;
  int silent = 0, restarts = 0;
  while (Clock::now() < end) {
    std::string state = "no answer";
    try {
      auto facts = nk::parse_flat_json(nk::http_get(url, 3s).body);
      state = facts.at("state");
      const long uptime = std::stol(facts.at("uptime_s"));
      if (uptime < last_uptime) {               // it began to count again
        ++restarts;
        first_delivered = 0;
      }
      last_uptime = uptime;
      delivered = std::stol(facts.at("delivered"));
      dropped = std::stol(facts.at("dropped"));
      most_waiting = std::max(most_waiting, std::stol(facts.at("waiting")));
      if (first_delivered < 0) first_delivered = delivered;
    } catch (const std::exception&) {           // no connection, no JSON or a missing field
      ++silent;
    }
    if (state != last_state) {
      const auto t = std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - start).count();
      std::cout << "  " << t << " s: " << state << std::endl;
      last_state = state;
    }
    std::this_thread::sleep_for(1s);
  }
  std::cout << "delivered " << delivered - first_delivered << ", most waiting " << most_waiting << ", dropped "
            << dropped << ", restarts " << restarts << ", questions without an answer " << silent << "\n";
  const bool fine = last_state == "Online" && dropped == 0 && restarts == 0 && delivered > first_delivered;
  std::cout << (fine ? "no complaint\n" : "look into it\n");
  return fine ? 0 : 1;
}
