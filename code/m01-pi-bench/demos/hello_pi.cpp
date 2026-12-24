// Asks Linux which machine this program is running on.
#include <sys/utsname.h>  // uname()
#include <iostream>
#include <thread>         // hardware_concurrency()

int main() {
  utsname info{};  // a struct that Linux fills in for us
  if (uname(&info) != 0) {
    std::cerr << "uname failed\n";
    return 1;
  }
  std::cout << "host name:    " << info.nodename << "\n";
  std::cout << "system:       " << info.sysname << " " << info.release << "\n";
  std::cout << "processor:    " << info.machine << "\n";
  std::cout << "cores:        " << std::thread::hardware_concurrency() << "\n";
  std::cout << "pointer size: " << sizeof(void*) * 8 << " bits\n";
  return 0;
}
