// Eight switches in one byte: look at one, switch it on, off or over, and leave the others alone.
#include <iomanip>
#include <iostream>
#include <string>

constexpr unsigned alarm = 0x80;   // 1000 0000
constexpr unsigned red = 0x04;     // 0000 0100
constexpr unsigned yellow = 0x02;  // 0000 0010
constexpr unsigned green = 0x01;   // 0000 0001

std::string to_binary(unsigned value) {
  std::string text;
  for (unsigned place = 0x80; place > 0; place = place / 2) {
    text += (value & place) != 0 ? '1' : '0';
    if (place == 0x10) text += ' ';
  }
  return text;
}

void show(const std::string& what, unsigned status) {
  std::cout << std::left << std::setw(22) << what << to_binary(status) << "\n";
}

int main() {
  unsigned status = 0x8D;
  show("at the start", status);
  std::cout << "  alarm:  " << ((status & alarm) != 0 ? "on" : "off") << "\n";
  std::cout << "  yellow: " << ((status & yellow) != 0 ? "on" : "off") << "\n";

  status |= yellow;
  show("yellow on", status);
  status |= yellow;
  show("yellow on, again", status);
  status &= ~alarm;
  show("alarm off", status);
  status ^= red;
  show("red over", status);
  status ^= red;
  show("red over, again", status);

  std::cout << "\n";
  show("red | green", red | green);
  show("with + instead of |", status + yellow);  // yellow is on already: watch what this does
  return 0;
}
