// Switches a symbolic link 20000 times, in two ways, while another thread keeps following it.
#include <stdlib.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <iostream>
#include <string>
#include <thread>

namespace fs = std::filesystem;

void try_it(const std::string& name, const fs::path& link,
            const std::function<void(const std::string&)>& point_to) {
  point_to("one");
  std::atomic<bool> done{false};
  long looks = 0, missing = 0;
  std::thread reader([&] {   // plays a device that starts at a random moment
    while (!done) {
      std::error_code error;
      const fs::path target = fs::read_symlink(link, error);
      ++looks;
      if (error) ++missing;
    }
  });
  for (int i = 0; i < 20000; ++i) point_to(i % 2 ? "one" : "two");
  done = true;
  reader.join();
  std::cout << name << ": looked " << looks << " times, link missing " << missing << " times\n";
}

int main() {
  char folder[] = "/tmp/swap_link_XXXXXX";
  if (::mkdtemp(folder) == nullptr) return 1;
  const fs::path link = fs::path(folder) / "current";
  const fs::path temporary = fs::path(folder) / ".current.tmp";

  try_it("delete, then create", link, [&](const std::string& target) {
    fs::remove(link);
    fs::create_symlink(target, link);
  });
  try_it("create, then rename", link, [&](const std::string& target) {
    fs::create_symlink(target, temporary);
    fs::rename(temporary, link);   // replaces the old link in one step
  });
  fs::remove_all(folder);
}
