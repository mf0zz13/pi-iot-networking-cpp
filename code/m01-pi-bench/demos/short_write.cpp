// Makes write() come up short on purpose, by pretending the disk is nearly full.
#include <sys/resource.h>  // setrlimit()
#include <unistd.h>
#include <cerrno>
#include <csignal>
#include <cstdlib>  // mkstemp()
#include <cstring>
#include <iostream>
#include <string>

// Stage set-up, not today's subject: no file this program writes may pass 1000 bytes.
bool pretend_disk_holds_1000_bytes() {
  std::signal(SIGXFSZ, SIG_IGN);  // report the limit as an error instead of killing us
  const rlimit limit{1000, 1000};
  return setrlimit(RLIMIT_FSIZE, &limit) == 0;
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
  if (!pretend_disk_holds_1000_bytes()) {
    const int error = errno;
    std::cerr << "setrlimit: " << std::strerror(error) << "\n";
    return 1;
  }
  char path[] = "/tmp/short_write-XXXXXX";  // mkstemp makes a new file and fills in the X's
  const int fd = mkstemp(path);
  if (fd < 0) {
    const int error = errno;
    std::cerr << "mkstemp: " << std::strerror(error) << "\n";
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
  unlink(path);  // delete the file that we made
  return 0;
}
