// One open, one read, one write, one close: four system calls, nothing hidden.
#include <fcntl.h>   // open()
#include <unistd.h>  // read(), write(), close(), getpid()
#include <iostream>

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: first_read FILE\n";
    return 2;
  }
  std::cerr << "my process id is " << getpid() << "\n";

  const int fd = open(argv[1], O_RDONLY);
  if (fd < 0) {
    std::cerr << "open failed\n";
    return 1;
  }
  std::cerr << "open gave me file descriptor " << fd << "\n";

  char buffer[64];
  const ssize_t got = read(fd, buffer, sizeof buffer);
  close(fd);
  if (got < 0) {
    std::cerr << "read failed\n";
    return 1;
  }
  std::cerr << "read gave me " << got << " bytes\n";

  const ssize_t put = write(1, buffer, static_cast<std::size_t>(got));
  return put == got ? 0 : 1;
}
