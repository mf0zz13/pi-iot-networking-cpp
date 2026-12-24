// What is left behind after a move? It depends on the type.
#include <iostream>
#include <memory>
#include <string>
#include <utility>

int main() {
  std::string text = "a log line that is too long to fit inside the string object";
  const std::string copied = text;            // copy: two sets of characters
  const std::string moved = std::move(text);  // move: the characters change owner
  std::cout << "copied has " << copied.size() << " characters, moved has " << moved.size() << "\n";
  text = "new content";  // a moved-from object may be given a new value
  std::cout << "text is usable again: " << text << "\n";

  std::unique_ptr<int> first = std::make_unique<int>(48200);  // an int on the heap, one owner
  std::unique_ptr<int> second = std::move(first);
  std::cout << "first is " << (first ? "full" : "empty") << ", second holds " << *second << "\n";

  int fd = 3;
  const int taken = std::move(fd);  // an int has nothing to hand over, so it is copied
  std::cout << "fd is still " << fd << ", taken is " << taken << "\n";
  const int exchanged = std::exchange(fd, -1);  // returns the old value, stores the new one
  std::cout << "fd is now " << fd << ", exchanged is " << exchanged << "\n";
  return 0;
}
