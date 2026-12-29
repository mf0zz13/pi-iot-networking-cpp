// What "=" does to an object in C++, and what one "&" changes.
#include <iostream>
#include <string>

struct Settings {
  std::string path;
  int samples;
};

void change_a_copy(Settings s) { s.samples = 100; }
void change_the_original(Settings& s) { s.samples = 100; }

int main() {
  Settings a{"/tmp/log.csv", 5};
  Settings b = a;  // a second, independent object
  b.samples = 9;
  std::cout << "a has " << a.samples << ", b has " << b.samples << "\n";

  Settings& same = a;  // not an object: a second name for a
  same.samples = 7;
  std::cout << "after changing 'same':     a has " << a.samples << "\n";

  change_a_copy(a);
  std::cout << "after change_a_copy:       a has " << a.samples << "\n";
  change_the_original(a);
  std::cout << "after change_the_original: a has " << a.samples << "\n";
  return 0;
}
