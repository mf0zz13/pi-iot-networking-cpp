// Averages one temperature reading per second over a whole day. The answer is absurd: why?
#include <iostream>

int main() {
  const int millidegrees = 48212;       // the same reading all day, to keep it easy to check
  const int seconds = 24 * 60 * 60;
  int sum = 0;
  for (int i = 0; i < seconds; ++i) sum += millidegrees;
  std::cout << "average: " << sum / seconds / 1000.0 << " C\n";
  return 0;
}
