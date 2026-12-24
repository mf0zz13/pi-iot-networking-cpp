// A copied descriptor number goes stale, and then points at somebody else's file.
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <cstring>
#include <iostream>

void report(const char* what, int result) {
  const int error = errno;  // printing may overwrite errno, so save it first
  std::cout << what << ": " << result;
  if (result < 0) std::cout << " (" << std::strerror(error) << ")";
  std::cout << "\n";
}

int main() {
  const int sensor = open("/dev/zero", O_RDONLY);
  const int copy = sensor;  // copies the number, not the open file
  report("sensor", sensor);
  report("copy  ", copy);

  char byte = 0;
  report("close(sensor)", close(sensor));
  report("read(copy)", static_cast<int>(read(copy, &byte, 1)));

  const int log = open("/dev/null", O_WRONLY);  // a different file altogether
  report("log   ", log);
  report("close(copy)", close(copy));  // "tidying up" a number we no longer own
  report("write(log)", static_cast<int>(write(log, "x", 1)));
  return 0;
}
