// Reads one word from standard input and prints it back. It has a real memory bug.
#include <unistd.h>
#include <iostream>
#include <vector>

void show_word(int fd) {
  std::vector<char> buffer(8);
  const ssize_t got = read(fd, buffer.data(), buffer.size());
  if (got < 0) return;
  const std::size_t length = static_cast<std::size_t>(got);
  buffer[length] = '\0';  // mark the end of the text
  std::cout << "you typed: " << buffer.data() << "\n";
}

int main() {
  show_word(0);
  return 0;
}
