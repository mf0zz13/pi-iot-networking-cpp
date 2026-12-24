// How a resolver finds an address: it walks down the tree of names and remembers what it hears.
// The "servers" here are only tables in memory. Nothing is sent.
#include <chrono>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <thread>  // only for std::this_thread::sleep_for
#include <utility>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

struct Reply {
  bool referral;             // true: "I don't know, ask the servers of this zone"
  std::string value;         // the zone to ask next, or the final address
  std::chrono::seconds ttl;  // how long this may be remembered
};

// What each server knows. Nobody knows everything.
const std::map<std::string, std::map<std::string, Reply>> servers = {
    {".", {{"com", {true, "com", 172800s}}}},
    {"com", {{"example.com", {true, "example.com", 172800s}}}},
    {"example.com", {{"www.example.com", {false, "93.184.216.34", 2s}}}},
};

bool is_inside(const std::string& name, const std::string& zone) {
  return name == zone || name.ends_with("." + zone);
}

class Resolver {
 public:
  std::string lookup(const std::string& name) {
    std::string zone = ".";
    // Start as far down the tree as memory allows.
    for (const auto& [known, entry] : cache_) {
      if (Clock::now() >= entry.expires || !is_inside(name, known)) continue;
      if (!entry.reply.referral) {
        std::cout << "  from memory\n";
        return entry.reply.value;
      }
      if (known.size() > zone.size()) zone = known;
    }
    while (true) {
      const auto [about, reply] = ask(zone, name);
      cache_[about] = {reply, Clock::now() + reply.ttl};
      if (!reply.referral) return reply.value;
      zone = reply.value;
    }
  }

 private:
  struct Entry {
    Reply reply;
    Clock::time_point expires;
  };

  std::pair<std::string, Reply> ask(const std::string& zone, const std::string& name) {
    for (const auto& [about, reply] : servers.at(zone)) {
      if (!is_inside(name, about)) continue;
      std::cout << "  ask a server for \"" << zone << "\": "
                << (reply.referral ? "try the servers for " : "the address is ") << reply.value
                << "\n      (remember for " << reply.ttl.count() << " s)\n";
      return {about, reply};
    }
    throw std::runtime_error(name + " does not exist");
  }

  std::map<std::string, Entry> cache_;
};

int main() {
  Resolver resolver;
  const auto show = [&resolver](const std::string& when) {
    std::cout << when << "\n";
    const std::string address = resolver.lookup("www.example.com");
    std::cout << "  = " << address << "\n";
  };
  show("first lookup");
  show("right after that");
  std::this_thread::sleep_for(2100ms);
  show("two seconds later");
}
