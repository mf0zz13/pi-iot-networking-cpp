// The same job twice: closing by hand, then letting a destructor do it.
#include <fcntl.h>
#include <unistd.h>
#include <iostream>
#include <string>

// Stores the first byte of a file in `byte`. False if that does not work.
bool first_byte_by_hand(const std::string& path, char& byte) {
  const int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) return false;
  if (read(fd, &byte, 1) != 1) return false;  // the bug: no close() on this way out
  close(fd);
  return true;
}

class FdGuard {
 public:
  explicit FdGuard(int fd) : fd_(fd) {}  // from now on this object owns fd
  ~FdGuard() {                           // runs on every way out of the block
    if (fd_ >= 0) close(fd_);            // -1 means that open() failed: nothing to close
  }
  FdGuard(const FdGuard&) = delete;  // lesson 4 explains these two lines
  FdGuard& operator=(const FdGuard&) = delete;
  int get() const { return fd_; }

 private:
  int fd_;
};

bool first_byte_with_guard(const std::string& path, char& byte) {
  const FdGuard fd(open(path.c_str(), O_RDONLY));
  if (fd.get() < 0) return false;
  return read(fd.get(), &byte, 1) == 1;
}

// The kernel gives out the lowest free number, so a rising number means a leak.
int next_free_fd() {
  const int fd = open("/dev/null", O_RDONLY);
  close(fd);
  return fd;
}

int main() {
  char byte = 0;
  std::cout << "next free descriptor: " << next_free_fd() << "\n";
  for (int i = 0; i < 3; ++i) {
    first_byte_by_hand("/tmp", byte);  // a folder: open() works, read() fails
    std::cout << "by hand,    next free: " << next_free_fd() << "\n";
  }
  for (int i = 0; i < 3; ++i) {
    first_byte_with_guard("/tmp", byte);
    std::cout << "with guard, next free: " << next_free_fd() << "\n";
  }
  return 0;
}
