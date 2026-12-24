// The same job twice: closing by hand, then letting a destructor do it.
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <iostream>
#include <string>
#include <system_error>

// Opens a file or throws. std::system_error carries the errno value to whoever catches it.
int open_or_throw(const std::string& path) {
  const int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) throw std::system_error(errno, std::generic_category(), "open " + path);
  return fd;
}

// Reads one byte or throws. A folder can be opened, but reading it fails.
void read_one_byte(int fd) {
  char byte = 0;
  if (read(fd, &byte, 1) < 0) throw std::system_error(errno, std::generic_category(), "read");
}

void by_hand(const std::string& path) {
  const int fd = open_or_throw(path);
  read_one_byte(fd);  // throws: the next line never runs
  close(fd);
}

class FdGuard {
 public:
  explicit FdGuard(int fd) : fd_(fd) {}  // acquire: from now on this object owns fd
  ~FdGuard() {                           // release: runs on every way out of the scope
    std::cout << "  ~FdGuard closes " << fd_ << "\n";
    close(fd_);
  }
  FdGuard(const FdGuard&) = delete;             // lesson 3 explains these two lines
  FdGuard& operator=(const FdGuard&) = delete;
  int get() const { return fd_; }

 private:
  int fd_;
};

void with_guard(const std::string& path) {
  const FdGuard fd(open_or_throw(path));
  read_one_byte(fd.get());
}

// The kernel always hands out the lowest free number, so a rising number means a leak.
int next_free_fd() {
  const int fd = open_or_throw("/dev/null");
  close(fd);
  return fd;
}

int main() {
  std::cout << "next free descriptor: " << next_free_fd() << "\n";
  for (int i = 0; i < 3; ++i) {
    try {
      by_hand("/tmp");
    } catch (const std::system_error& e) {
      std::cout << "by_hand:    " << e.what() << ", next free: " << next_free_fd() << "\n";
    }
  }
  for (int i = 0; i < 3; ++i) {
    try {
      with_guard("/tmp");
    } catch (const std::system_error& e) {
      std::cout << "with_guard: " << e.what() << ", next free: " << next_free_fd() << "\n";
    }
  }
  try {
    with_guard("/no/such/file");
  } catch (const std::system_error& e) {
    std::cout << "code " << e.code().value() << ", missing file? " << std::boolalpha
              << (e.code() == std::errc::no_such_file_or_directory) << "\n";
  }
  return 0;
}
