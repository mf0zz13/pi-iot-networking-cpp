// Hands a small function, written on the spot, to the library in repeat.hpp.
#include <iostream>

#include "repeat.hpp"

int main() {
  using namespace std::chrono_literals;  // lets us write 200ms

  int sum = 0;
  int last = 4;  // the job says "enough" at this call

  const auto start = std::chrono::steady_clock::now();
  const int calls = pace::repeat(10, 200ms, [last, &sum](int i) {
    sum += i;
    std::cout << "call " << i << ", sum " << sum << std::endl;
    return i < last;  // false: enough
  });
  const auto elapsed = std::chrono::steady_clock::now() - start;

  std::cout << calls << " calls, sum " << sum << ", "
            << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() << " ms\n";
  return 0;
}
