// Reads a file, or standard input, to the end and reports what every read returned.
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>    // errno
#include <cstring>   // std::strerror()
#include <iostream>
#include <string>

int main(int argc, char** argv) {
  int fd = 0;  // no argument: read standard input
  if (argc == 2) {
    fd = open(argv[1], O_RDONLY);
    if (fd < 0) {
      const int error = errno;  // save it first: later calls may overwrite it
      std::cerr << "open " << argv[1] << ": error " << error << ", " << std::strerror(error) << "\n";
      return 1;
    }
  }

  char buffer[4096];
  long total = 0;
  while (true) {
    const ssize_t got = read(fd, buffer, sizeof buffer);
    if (got < 0) {
      const int error = errno;
      std::cerr << "read: error " << error << ", " << std::strerror(error) << "\n";
      return 1;
    }
    std::cout << "asked for " << sizeof buffer << ", got " << got << std::endl;  // endl: show it now
    if (got == 0) break;  // the end: nothing more will ever come
    total += got;
  }
  std::cout << "total " << total << " bytes\n";
  return 0;
}
