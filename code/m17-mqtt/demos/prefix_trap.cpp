// A broker in 20 lines, inside one program: no network, only the idea. It also shows why a
// broker must not compare topics letter by letter.
#include <functional>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

class Board {
 public:
  using Handler = std::function<void(const std::string& topic, const std::string& text)>;

  void subscribe(std::string beginning, Handler handler) {
    readers_.emplace_back(std::move(beginning), std::move(handler));
  }

  // The writer does not know who reads, or whether anybody does. It gets the number back only so
  // that we can print it.
  int publish(const std::string& topic, const std::string& text) const {
    int copies = 0;
    for (const auto& [beginning, handler] : readers_) {
      if (!topic.starts_with(beginning)) continue;   // looks reasonable, and is wrong
      handler(topic, text);
      ++copies;
    }
    return copies;
  }

 private:
  std::vector<std::pair<std::string, Handler>> readers_;
};

int main() {
  Board board;
  const auto reader = [](const std::string& name) {
    return [name](const std::string& topic, const std::string& text) {
      std::cout << "  " << name << " reads " << topic << ": " << text << "\n";
    };
  };
  board.subscribe("sentinel", reader("logbook"));
  board.subscribe("sentinel/bench-1", reader("alarm for bench-1"));

  for (const auto& [topic, text] : std::vector<std::pair<std::string, std::string>>{
           {"sentinel/bench-1/status", "offline"},
           {"sentinel/bench-10/status", "offline"},
           {"garden/pump", "off"}}) {
    std::cout << "publish " << topic << "\n";
    const int copies = board.publish(topic, text);
    std::cout << "  copies: " << copies << "\n";
  }
}
