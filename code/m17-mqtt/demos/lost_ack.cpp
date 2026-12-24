// What "at least once" means for an LED. The network is played by a loop: the second
// confirmation gets lost, so the sender has to send the second message again.
#include <iostream>
#include <string>
#include <vector>

struct Led {
  bool on = false;
  void obey(const std::string& command) {
    if (command == "toggle") on = !on;
    if (command == "on") on = true;
    if (command == "off") on = false;
  }
};

void play(const std::vector<std::string>& commands) {
  Led led;
  int confirmations = 0;
  for (const std::string& command : commands) {
    bool confirmed = false;
    while (!confirmed) {                  // QoS 1: keep the message until it is confirmed
      led.obey(command);                  // it arrived ...
      confirmed = ++confirmations != 2;   // ... but the 2nd confirmation never comes back
      std::cout << "  " << command << " -> LED " << (led.on ? "on" : "off")
                << (confirmed ? "" : "   (confirmation lost)") << "\n";
    }
  }
  std::cout << "  the end: LED " << (led.on ? "on" : "off") << "\n";
}

int main() {
  std::cout << "commands that change something:\n";
  play({"toggle", "toggle"});    // on, then off again
  std::cout << "commands that name the result:\n";
  play({"on", "off"});
}
