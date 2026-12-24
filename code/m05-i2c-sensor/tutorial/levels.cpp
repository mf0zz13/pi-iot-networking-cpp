// levels: the same rises in temperature, judged with and without a memory. No hardware needed.
#include <iomanip>
#include <iostream>

int simple_level(double rise) {
  if (rise >= 1.0) return 2;
  if (rise >= 0.5) return 1;
  return 0;
}

// 0 = near the reference, 1 = warmer, 2 = much warmer.
// Going up needs the full step. Going down needs a bit extra, so the LEDs don't flicker.
int next_level(int level, double rise) {
  constexpr double step = 0.5;
  constexpr double extra = 0.15;
  while (level < 2 && rise >= (level + 1) * step) ++level;
  while (level > 0 && rise < level * step - extra) --level;
  return level;
}

int main() {
  int level = 0;
  std::cout << "rise   simple  with memory\n";
  for (const double rise : {0.44, 0.50, 0.44, 0.50, 0.44, 0.31, 1.06, 0.94, 1.00, 0.81}) {
    level = next_level(level, rise);
    std::cout << std::fixed << std::setprecision(2) << rise << "   " << simple_level(rise) << "       "
              << level << "\n";
  }
}
