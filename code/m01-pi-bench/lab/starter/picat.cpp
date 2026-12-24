// picat: copy files, or standard input, to standard output using raw system calls.
//   picat [FILE...]      "-" means standard input; no FILE at all means the same
// Exit code: 0 everything was copied, 1 something failed, 2 it was called wrongly.
//
// Six TODOs. Replace each `throw` with your code. The numbers are the order that lets you test
// earliest, not the order in this file.
#include <fcntl.h>   // open()
#include <unistd.h>  // read(), write(), close()
#include <cerrno>    // errno
#include <cstring>   // std::strerror()
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

constexpr int kStandardInput = 0;
constexpr int kStandardOutput = 1;

// Prints "picat: NAME: reason" on standard error. `error` is a saved copy of errno.
void complain(const std::string& name, int error) {
  // TODO 1: print the message in exactly that form, ending with a newline.
  throw std::logic_error("TODO 1: complain about " + name + ", error " + std::to_string(error));
}

// Writes all `size` bytes, however many calls that takes. False: a write failed, see errno.
bool write_all(int fd, const char* data, std::size_t size) {
  // TODO 2: write() may accept fewer bytes than you offer. Keep going until none are left.
  //         These three lines only keep the compiler quiet; delete them.
  (void)fd;
  (void)data;
  (void)size;
  throw std::logic_error("TODO 2: write_all");
}

// The two kinds of failure need different reactions, so one bool is not enough.
enum class CopyResult { Ok, InputFailed, OutputFailed };

// Copies everything from fd to standard output. `name` is only used in error messages.
CopyResult copy_to_stdout(int fd, const std::string& name) {
  // TODO 3: read a buffer, write_all it to kStandardOutput, repeat until the input ends.
  //         read failed:      complain(name, ...)     and return InputFailed
  //         write_all failed: complain("stdout", ...) and return OutputFailed
  (void)fd;  // delete this line
  throw std::logic_error("TODO 3: copy_to_stdout " + name);
}

// Opens one input, copies it, and closes it again.
CopyResult copy_one(const std::string& name) {
  if (name == "-") return copy_to_stdout(kStandardInput, "stdin");  // not ours to close

  // TODO 5: open the file read-only, copy it, close it, return the result of the copy.
  //         open failed: complain(name, ...) and return InputFailed
  throw std::logic_error("TODO 5: copy_one " + name);
}

int run(std::vector<std::string> names) {
  // TODO 6: if any name starts with '-' and is longer than one character,
  //         print "usage: picat [FILE...]" on standard error and return 2.
  //         Do this before copying anything.

  if (names.empty()) names.push_back("-");

  // TODO 4: call copy_one for each name, in order, and return the right exit code.
  //         InputFailed: remember it, go on with the next name, return 1 at the end.
  //         OutputFailed: return 1 at once.
  throw std::logic_error("TODO 4: copy every name");
}

int main(int argc, char** argv) {
  try {
    return run(std::vector<std::string>(argv + 1, argv + argc));  // arguments without our own name
  } catch (const std::logic_error& unfinished) {
    std::cerr << "picat is not finished: " << unfinished.what() << "\n";
    return 70;
  }
}
