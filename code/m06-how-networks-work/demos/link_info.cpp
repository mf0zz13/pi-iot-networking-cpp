// Lists the network interfaces and the state of their links, as the kernel reports them.
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>

// Every file in /sys/class/net/<interface>/ holds one value on one line.
std::string read_value(const std::filesystem::path& file) {
  std::ifstream in(file);
  std::string value;
  // The file exists, yet reading it can still fail: "carrier" of an interface that is
  // switched off gives an error instead of a value. So check the read, not only the open.
  if (!std::getline(in, value)) return "?";
  return value;
}

int main() {
  std::cout << std::left << std::setw(10) << "name" << std::setw(19) << "mac" << std::setw(9)
            << "state" << std::setw(9) << "carrier" << "Mbit/s\n";
  for (const auto& entry : std::filesystem::directory_iterator("/sys/class/net")) {
    const std::filesystem::path dir = entry.path();
    std::cout << std::setw(10) << dir.filename().string() << std::setw(19)
              << read_value(dir / "address") << std::setw(9) << read_value(dir / "operstate")
              << std::setw(9) << read_value(dir / "carrier") << read_value(dir / "speed") << "\n";
  }
}
