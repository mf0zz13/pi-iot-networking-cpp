// How much current does each LED take from its pin, and does the whole board stay in budget?
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

struct Led {
  std::string name;
  double drop_volts;  // the voltage the LED keeps for itself while it is lit
};

constexpr double pin_volts = 3.3;     // a Pi pin that is switched on
constexpr double pin_limit_ma = 8.0;  // our design limit for one pin of a Pi 4B
constexpr double all_limit_ma = 50.0; // for all GPIO pins together

// Ohm's law: I = U / R. Volts divided by ohms gives amperes, times 1000 gives milliamperes.
double current_ma(double led_drop_volts, double ohms) {
  return (pin_volts - led_drop_volts) / ohms * 1000.0;
}

int main() {
  const std::vector<Led> leds{{"red", 2.0}, {"yellow", 2.1}, {"green", 2.2}};
  std::cout << std::fixed << std::setprecision(1);
  for (const double ohms : {330.0, 100.0}) {
    std::cout << "with " << ohms << " ohm resistors\n";
    double total = 0;
    for (const Led& led : leds) {
      const double ma = current_ma(led.drop_volts, ohms);
      total += ma;
      std::cout << "  " << std::setw(6) << led.name << std::setw(6) << ma << " mA  "
                << (ma <= pin_limit_ma ? "ok" : "TOO MUCH for one pin") << "\n";
    }
    std::cout << "     all" << std::setw(6) << total << " mA  "
              << (total <= all_limit_ma ? "ok" : "TOO MUCH for the Pi") << "\n";
  }
  return 0;
}
