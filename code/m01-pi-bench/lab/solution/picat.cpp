// picat: copy files, or standard input, to standard output using raw system calls.
//   picat [FILE...]      "-" means standard input; no FILE at all means the same
// Exit code: 0 everything was copied, 1 something failed, 2 it was called wrongly.
#include <fcntl.h>   // open()
#include <unistd.h>  // read(), write(), close()
#include <cerrno>    // errno
#include <cstring>   // std::strerror()
#include <iostream>
#include <string>
#include <vector>

constexpr int kStandardInput = 0;
constexpr int kStandardOutput = 1;

// Prints "picat: NAME: reason" on standard error. `error` is a saved copy of errno.
void complain(const std::string& name, int error) {
  std::cerr << "picat: " << name << ": " << std::strerror(error) << "\n";
}

// Writes all `size` bytes, however many calls that takes. False: a write failed, see errno.
bool write_all(int fd, const char* data, std::size_t size) {
  while (size > 0) {
    const ssize_t put = write(fd, data, size);
    if (put < 0) return false;
    data += put;  // carry on after the bytes the kernel accepted
    size -= static_cast<std::size_t>(put);
  }
  return true;
}

// The two kinds of failure need different reactions, so one bool is not enough.
enum class CopyResult { Ok, InputFailed, OutputFailed };

// Copies everything from fd to standard output. `name` is only used in error messages.
CopyResult copy_to_stdout(int fd, const std::string& name) {
  char buffer[4096];
  while (true) {
    const ssize_t got = read(fd, buffer, sizeof buffer);
    if (got < 0) {
      complain(name, errno);
      return CopyResult::InputFailed;
    }
    if (got == 0) return CopyResult::Ok;  // the only sign that the input has ended
    if (!write_all(kStandardOutput, buffer, static_cast<std::size_t>(got))) {
      complain("stdout", errno);
      return CopyResult::OutputFailed;
    }
  }
}

// Opens one input, copies it, and closes it again.
CopyResult copy_one(const std::string& name) {
  if (name == "-") return copy_to_stdout(kStandardInput, "stdin");  // not ours to close

  const int fd = open(name.c_str(), O_RDONLY);
  if (fd < 0) {
    complain(name, errno);
    return CopyResult::InputFailed;
  }
  const CopyResult result = copy_to_stdout(fd, name);
  close(fd);
  return result;
}

int run(std::vector<std::string> names) {
  for (const std::string& name : names) {
    if (name.size() > 1 && name[0] == '-') {
      std::cerr << "usage: picat [FILE...]\n";
      return 2;
    }
  }
  if (names.empty()) names.push_back("-");

  int exit_code = 0;
  for (const std::string& name : names) {
    const CopyResult result = copy_one(name);
    if (result == CopyResult::OutputFailed) return 1;  // nowhere left to write to
    if (result == CopyResult::InputFailed) exit_code = 1;  // remember, but try the rest
  }
  return exit_code;
}

int main(int argc, char** argv) {
  return run(std::vector<std::string>(argv + 1, argv + argc));  // arguments without our own name
}
