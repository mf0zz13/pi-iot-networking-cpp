// Where objects live, and what "=" does to them in C++.
#include <iostream>
#include <string>
#include <vector>

struct Settings {
  std::string path;
  int samples;
};

void change_a_copy(Settings s) { s.samples = 100; }
void change_the_original(Settings& s) { s.samples = 100; }

int main() {
  Settings a{"/tmp/log.csv", 5};  // the object itself is on the stack, not a pointer to it
  Settings b = a;                 // a second, independent object
  b.samples = 9;
  std::cout << "a.samples = " << a.samples << ", b.samples = " << b.samples << "\n";

  Settings& same = a;  // not an object: a second name for a
  same.samples = 7;
  std::cout << "after changing 'same': a.samples = " << a.samples << "\n";

  change_a_copy(a);
  std::cout << "after change_a_copy: " << a.samples << "\n";
  change_the_original(a);
  std::cout << "after change_the_original: " << a.samples << "\n";

  std::vector<char> buffer;  // a small object on the stack...
  std::cout << "empty vector:       " << sizeof buffer << " bytes on the stack\n";
  buffer.resize(1'000'000);  // ...whose characters live on the heap
  std::cout << "a million elements: " << sizeof buffer << " bytes on the stack, "
            << buffer.size() << " on the heap\n";
  return 0;
}
