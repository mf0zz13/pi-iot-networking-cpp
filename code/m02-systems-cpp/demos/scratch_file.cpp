// A move-only class: it owns one file on disk and deletes it when its life ends.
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
  explicit ScratchFile(std::string path) : path_(std::move(path)) {
    const int fd = open(path_.c_str(), O_WRONLY | O_CREAT, 0644);
    if (fd < 0) throw std::system_error(errno, std::generic_category(), "create " + path_);
    close(fd);
  }
  ~ScratchFile() { remove(); }

  ScratchFile(const ScratchFile&) = delete;             // no copy construction
  ScratchFile& operator=(const ScratchFile&) = delete;  // no copy assignment

  // Move construction: take the path, and leave the source owning nothing.
  ScratchFile(ScratchFile&& other) noexcept : path_(std::move(other.path_)) {
    other.path_.clear();
  }
  // Move assignment: this object may already own a file, so finish with that one first.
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
  ScratchFile file("/tmp/scratch-" + std::to_string(number));
  return file;  // ownership leaves with the return value
}

int main() {
  ScratchFile a = make_scratch(1);
  std::cout << "a owns " << a.path() << "\n";

  // ScratchFile b = a;          // does not compile: copying is deleted
  ScratchFile b = std::move(a);  // compiles: we said that a gives it up
  std::cout << "a owns '" << a.path() << "', b owns '" << b.path() << "'\n";

  std::cout << "assigning file 2 to b:\n";
  b = make_scratch(2);

  std::vector<ScratchFile> files;
  files.push_back(std::move(b));
  files.push_back(make_scratch(3));
  std::cout << "end of main:\n";
  return 0;
}
