// Shows the three ways a program talks to the terminal that started it:
// its arguments come in; its output and its exit code go back.
#include <iostream>
#include <string>

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: greet NAME\n";  // problems go to standard error
    return 2;                            // 2: you called me wrongly
  }
  const std::string name = argv[1];
  std::cout << "Hello, " << name << "\n";  // results go to standard output
  return 0;                                // 0: it worked
}
