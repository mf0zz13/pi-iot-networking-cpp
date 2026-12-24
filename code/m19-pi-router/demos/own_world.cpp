// Leaves the network of this machine and enters an empty one, with one system call.
// Needs sudo. Only this process is affected; when it ends, its private network is gone.
#include <net/if.h>
#include <sched.h>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "nk/error.hpp"

void look_around(const std::string& when) {
  std::cout << when << "\n";
  // Every process has this link. Its target names the network namespace the process lives in.
  std::cout << "  namespace   " << std::filesystem::read_symlink("/proc/self/ns/net").string() << "\n";

  std::cout << "  interfaces ";
  struct if_nameindex* const list = ::if_nameindex();   // ends with an entry whose index is 0
  if (list == nullptr) nk::throw_errno("if_nameindex");
  for (const auto* entry = list; entry->if_index != 0; ++entry) std::cout << " " << entry->if_name;
  ::if_freenameindex(list);

  std::ifstream routes("/proc/self/net/route");
  std::string line;
  std::getline(routes, line);   // the first line holds the column titles
  int count = 0;
  while (std::getline(routes, line)) ++count;
  std::cout << "\n  routes      " << count << "\n";
}

int main() {
  try {
    look_around("before:");
    if (::unshare(CLONE_NEWNET) < 0) nk::throw_errno("unshare (needs sudo)");
    look_around("after:");
  } catch (const std::system_error& problem) {
    std::cerr << "own_world: " << problem.what() << "\n";
    return 1;
  }
}
