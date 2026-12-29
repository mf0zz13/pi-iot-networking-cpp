// What is left behind after a move? It depends on the type.
#include <iostream>
#include <memory>
#include <string>
#include <utility>

int main() {
  // One int on the heap, with exactly one owner.
  std::unique_ptr<int> first = std::make_unique<int>(48200);
  std::unique_ptr<int> second = std::move(first);  // the owner changes
  std::cout << "unique_ptr: first is " << (first ? "full" : "empty") << ", second holds "
            << *second << "\n";

  std::string text = "a log line that is too long to fit inside the string object";
  const std::string copied = text;            // two sets of characters
  const std::string moved = std::move(text);  // one set, handed over
  std::cout << "string:     copied has " << copied.size() << " characters, moved has "
            << moved.size() << "\n";
  text = "new content";  // a moved-from object may be given a new value
  std::cout << "string:     text can be used again: " << text << "\n";

  int fd = 3;
  const int taken = std::move(fd);  // an int has nothing to hand over, so it is copied
  std::cout << "int:        fd is still " << fd << ", taken is " << taken << "\n";
  const int exchanged = std::exchange(fd, -1);  // returns the old value, stores the new one
  std::cout << "int:        fd is now " << fd << ", exchanged is " << exchanged << "\n";
  return 0;
}
