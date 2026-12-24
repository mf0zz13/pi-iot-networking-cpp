// Tries things that Sentinel needs, and things that it should never do.
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

#include <cerrno>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/unique_fd.hpp"

void report(const std::string& what, bool worked) {
  const int error = errno;   // save it: printing may change it
  std::cout << (worked ? "yes  " : "no   ") << what;
  if (!worked) std::cout << "  (" << std::strerror(error) << ")";
  std::cout << "\n";
}

void try_open(const std::string& what, const std::string& path, int flags) {
  const nk::UniqueFd fd(::open(path.c_str(), flags | O_CLOEXEC, 0600));
  report(what + " " + path, static_cast<bool>(fd));
}

int main() {
  std::cout << "user " << ::getuid() << "\n-- needed --\n";
  try_open("use", "/dev/gpiochip0", O_RDWR);
  try_open("use", "/dev/i2c-1", O_RDWR);
  try_open("read", "/sys/class/thermal/thermal_zone0/temp", O_RDONLY);
  const nk::UniqueFd tcp(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  report("open a TCP socket", static_cast<bool>(tcp));
  std::cout << "-- not needed --\n";
  try_open("read", "/etc/shadow", O_RDONLY);
  try_open("read the folder", "/home/pi", O_RDONLY);
  try_open("read the raw SD card", "/dev/mmcblk0", O_RDONLY);
  try_open("write", "/etc/m21-test", O_WRONLY | O_CREAT);
  try_open("write", "/var/tmp/m21-test", O_WRONLY | O_CREAT);
  const nk::UniqueFd raw(::socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC, 0));
  report("open a raw packet socket", static_cast<bool>(raw));
  ::unlink("/etc/m21-test");
  ::unlink("/var/tmp/m21-test");
}
