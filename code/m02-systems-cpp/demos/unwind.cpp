// An error that carries its reason up to main, and what is cleaned up on its way.
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

class FdGuard {
 public:
  explicit FdGuard(int fd) : fd_(fd) {}
  ~FdGuard() {
    std::cout << "  ~FdGuard closes " << fd_ << "\n";
    close(fd_);
  }
  FdGuard(const FdGuard&) = delete;
  FdGuard& operator=(const FdGuard&) = delete;
  int get() const { return fd_; }

 private:
  int fd_;
};

// Returns an open descriptor or does not return at all.
int open_or_throw(const std::string& path) {
  const int fd = open(path.c_str(), O_RDONLY);
  if (fd < 0) {
    const int error = errno;  // save it first: building the text below may change errno
    throw std::system_error(error, std::generic_category(), "open " + path);
  }
  return fd;
}

char read_one_byte(int fd) {
  char byte = 0;
  const ssize_t got = read(fd, &byte, 1);
  if (got < 0) throw std::system_error(errno, std::generic_category(), "read");
  if (got == 0) throw std::runtime_error("the file is empty");  // no errno to report here
  return byte;
}

// No if, no error code: a failure passes straight through this function.
void show_first_byte(const std::string& path) {
  const FdGuard fd(open_or_throw(path));
  const char byte = read_one_byte(fd.get());
  std::cout << "  first byte: " << byte << "\n";
}

int main() {
  for (const char* path : {"/etc/hostname", "/tmp", "/no/such/file", "/dev/null"}) {
    std::cout << path << "\n";
    try {
      show_first_byte(path);
    } catch (const std::system_error& e) {
      std::cout << "  caught: " << e.what() << "\n";
      if (e.code() == std::errc::no_such_file_or_directory) {
        std::cout << "  (error " << e.code().value() << ": check the spelling)\n";
      }
    } catch (const std::exception& e) {
      std::cout << "  caught, without errno: " << e.what() << "\n";
    }
  }
  return 0;
}
