// Asks an ACL file of mosquitto: which user may do what? No broker is involved.
//   who_may ACL_FILE USER...
// Understands the lines that this course uses: "user NAME", "topic ACCESS FILTER" and
// "pattern ACCESS FILTER" with %u for the user name. ACCESS is read, write or readwrite.
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "nk/mqtt.hpp"

struct Rule {
  std::string user;                // empty: for everybody
  std::string access, filter;
};

std::vector<Rule> load(const std::string& path) {
  std::ifstream file(path);
  if (!file) throw std::runtime_error("cannot read " + path);
  std::vector<Rule> rules;
  std::string user;
  for (std::string line; std::getline(file, line);) {
    std::istringstream words(line);
    std::string kind, access, filter;
    words >> kind;
    if (kind.empty() || kind[0] == '#') continue;
    if (kind == "user") {
      words >> user;
      continue;
    }
    words >> access >> filter;
    if ((kind != "topic" && kind != "pattern") || filter.empty() || (kind == "topic" && user.empty()) ||
        (access != "read" && access != "write" && access != "readwrite")) {
      throw std::runtime_error("this line is not understood: " + line);   // never guess about rights
    }
    rules.push_back({kind == "topic" ? user : "", access, filter});
  }
  return rules;
}

// No rule fits: no. That is the most important line of the program.
bool may(const std::vector<Rule>& rules, const std::string& user, const std::string& action, const std::string& topic) {
  for (const Rule& rule : rules) {
    if (!rule.user.empty() && rule.user != user) continue;
    if (rule.access != action && rule.access != "readwrite") continue;
    std::string filter = rule.filter;
    if (rule.user.empty()) {
      if (const auto at = filter.find("%u"); at != std::string::npos) filter.replace(at, 2, user);
    }
    if (nk::topic_matches(filter, topic)) return true;
  }
  return false;
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: who_may ACL_FILE USER...\n";
    return 2;
  }
  try {
    const std::vector<Rule> rules = load(argv[1]);
    std::cout << std::left << std::setw(32) << "topic";
    for (int i = 2; i < argc; ++i) std::cout << std::setw(13) << argv[i];
    std::cout << "\n";
    for (const char* device : {"sentinel-01", "sentinel-02"}) {
      for (const char* level : {"status", "telemetry", "command"}) {
        const std::string topic = std::string("sentinel/") + device + "/" + level;
        std::cout << std::setw(32) << topic;
        for (int i = 2; i < argc; ++i) {
          const std::string rights = std::string(may(rules, argv[i], "read", topic) ? "read " : "") +
                                     (may(rules, argv[i], "write", topic) ? "write" : "");
          std::cout << std::setw(13) << (rights.empty() ? "-" : rights);
        }
        std::cout << "\n";
      }
    }
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
