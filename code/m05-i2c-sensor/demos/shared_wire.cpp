// One wire, shared by two chips. Each one may pull it to ground or let go of it, nothing else.
#include <iomanip>
#include <iostream>
#include <vector>

enum class Hand { LetsGo, PullsLow };

// The pull-up lifts the wire. A single hand on it is enough to hold it down.
int level(const std::vector<Hand>& hands) {
  for (const Hand hand : hands) {
    if (hand == Hand::PullsLow) return 0;
  }
  return 1;
}

const char* name(Hand hand) { return hand == Hand::PullsLow ? "pulls low" : "lets go"; }

int main() {
  constexpr double volts = 3.3;
  constexpr double ohms = 1800;   // the pull-up on the Pi's own board
  std::cout << "Pi          TMP102      wire   through the pull-up\n" << std::fixed << std::setprecision(1);
  for (const Hand pi : {Hand::LetsGo, Hand::PullsLow}) {
    for (const Hand chip : {Hand::LetsGo, Hand::PullsLow}) {
      const int wire = level({pi, chip});
      const double milliamps = wire == 1 ? 0.0 : volts / ohms * 1000;
      std::cout << std::left << std::setw(12) << name(pi) << std::setw(12) << name(chip) << wire
                << "      " << milliamps << " mA\n";
    }
  }
}
