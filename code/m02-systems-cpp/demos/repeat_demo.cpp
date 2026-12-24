// Hands a small function, written on the spot, to the library in repeat.hpp.
#include <unistd.h>
#include <iostream>
#include <string>

#include "repeat.hpp"

int main() {
  using namespace std::chrono_literals;  // lets us write 200ms

  int fd = 1;  // standard output; we borrow it, so nobody closes it
  std::size_t written = 0;

  const auto start = std::chrono::steady_clock::now();
  const int calls = pace::repeat(5, 200ms, [fd, &written](int i) {
    const std::string line = "call " + std::to_string(i) + "\n";
    const ssize_t put = write(fd, line.data(), line.size());
    if (put < 0) return false;
    written += static_cast<std::size_t>(put);
    return i < 4;  // enough after four
  });
  const auto elapsed = std::chrono::steady_clock::now() - start;

  std::cout << calls << " calls, " << written << " bytes, "
            << std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count() << " ms\n";
  return 0;
}
