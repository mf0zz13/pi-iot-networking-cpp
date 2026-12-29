// A class that can be handed over: it owns one file on disk and deletes it at the end.
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <iostream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

class ScratchFile {
 public:
  explicit ScratchFile(const std::string& path) : path_(path) {
    // O_EXCL: fail if the file exists already. We only delete what we have created.
    const int fd = open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL, 0600);
    if (fd < 0) {
      const int error = errno;
      throw std::system_error(error, std::generic_category(), "create " + path);
    }
    close(fd);
  }
  ~ScratchFile() { remove(); }

  ScratchFile(const ScratchFile&) = delete;             // no: ScratchFile b = a;
  ScratchFile& operator=(const ScratchFile&) = delete;  // no: b = a;

  // Move construction: take the path, and leave the source owning nothing.
  ScratchFile(ScratchFile&& other) noexcept : path_(std::move(other.path_)) {
    other.path_.clear();
  }
  // Move assignment: this object may own a file already, so finish with that one first.
  ScratchFile& operator=(ScratchFile&& other) noexcept {
    if (this != &other) {
      remove();
      path_ = std::move(other.path_);
      other.path_.clear();
    }
    return *this;
  }

  const std::string& path() const { return path_; }

 private:
  void remove() noexcept {
    if (path_.empty()) return;  // empty means "I own nothing"
    std::cout << "  deleting " << path_ << "\n";
    unlink(path_.c_str());  // the system call that deletes a file
  }

  std::string path_;
};

ScratchFile make_scratch(int number) {
  ScratchFile file("/tmp/m02-scratch-" + std::to_string(number));
  return file;  // ownership leaves with the return value
}

int main() {
  try {
    ScratchFile a = make_scratch(1);
    std::cout << "a owns '" << a.path() << "'\n";

    // ScratchFile b = a;          // does not compile: copying is deleted
    ScratchFile b = std::move(a);  // compiles: we said that a gives it up
    std::cout << "a owns '" << a.path() << "', b owns '" << b.path() << "'\n";

    std::cout << "assigning file 2 to b:\n";
    b = make_scratch(2);

    std::vector<ScratchFile> files;
    files.push_back(std::move(b));
    files.push_back(make_scratch(3));
    std::cout << "end of the block:\n";
  } catch (const std::system_error& e) {
    std::cerr << "scratch_file: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
