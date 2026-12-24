// Makes write() come up short on purpose, by pretending the disk is nearly full.
#include <fcntl.h>
#include <sys/resource.h>  // setrlimit()
#include <unistd.h>
#include <cerrno>
#include <csignal>
#include <cstring>
#include <iostream>
#include <string>

// Stage set-up, not today's subject: no file this program writes may pass 1000 bytes.
void pretend_disk_holds_1000_bytes() {
  std::signal(SIGXFSZ, SIG_IGN);  // report the limit as an error instead of killing us
  const rlimit limit{1000, 1000};
  setrlimit(RLIMIT_FSIZE, &limit);
}

ssize_t write_and_report(int fd, const char* data, std::size_t size) {
  const ssize_t put = write(fd, data, size);
  const int error = errno;
  std::cout << "asked to write " << size << ", write returned " << put;
  if (put < 0) std::cout << " (" << std::strerror(error) << ")";
  std::cout << "\n";
  return put;
}

int main() {
  pretend_disk_holds_1000_bytes();
  const char* path = "/tmp/short_write.txt";
  const int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
  if (fd < 0) {
    std::cerr << path << ": " << std::strerror(errno) << "\n";
    return 1;
  }

  const std::string text(600, 'x');
  write_and_report(fd, text.data(), text.size());                  // fits
  const ssize_t put = write_and_report(fd, text.data(), text.size());  // only partly fits
  if (put > 0) {
    // Carry on from the first byte that was NOT written.
    const std::size_t done = static_cast<std::size_t>(put);
    write_and_report(fd, text.data() + done, text.size() - done);
  }
  close(fd);
  unlink(path);  // delete the file again
  return 0;
}
