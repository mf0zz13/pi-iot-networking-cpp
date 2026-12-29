// When does an object end? At a line that you can point to.
#include <iostream>
#include <string>
#include <vector>

// Reports the beginning and the end of its own life.
class Witness {
 public:
  explicit Witness(const std::string& name) : name_(name) {
    std::cout << "  " << name_ << " begins\n";
  }
  ~Witness() { std::cout << "  " << name_ << " ends\n"; }

 private:
  std::string name_;
};

void visit(bool leave_early) {
  const Witness first("first");
  const Witness second("second");
  if (leave_early) {
    std::cout << "  return\n";
    return;
  }
  const Witness third("third");
  std::cout << "  last line\n";
}

int main() {
  std::cout << "visit, to the end:\n";
  visit(false);
  std::cout << "visit, leaving early:\n";
  visit(true);

  std::vector<char> buffer;  // a small object on the stack...
  std::cout << "empty vector:       " << sizeof buffer << " bytes on the stack\n";
  buffer.resize(1'000'000);  // ...whose elements live on the heap
  std::cout << "a million elements: " << sizeof buffer << " bytes on the stack, "
            << buffer.size() << " on the heap\n";
  return 0;
}
