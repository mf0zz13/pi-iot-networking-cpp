// M02 — a file descriptor that closes itself (RAII).
#pragma once
#include <unistd.h>
#include <utility>

namespace nk {

// Exactly one UniqueFd owns a descriptor. It can be moved (ownership changes hands) but not
// copied: two owners would both call close(), and the second close could hit a descriptor
// number that the kernel has already given to somebody else.
class UniqueFd {
 public:
  explicit UniqueFd(int fd = -1) noexcept : fd_(fd) {}
  ~UniqueFd() { reset(); }

  UniqueFd(const UniqueFd&) = delete;
  UniqueFd& operator=(const UniqueFd&) = delete;

  UniqueFd(UniqueFd&& other) noexcept : fd_(other.release()) {}
  UniqueFd& operator=(UniqueFd&& other) noexcept {
    if (this != &other) reset(other.release());
    return *this;
  }

  int get() const noexcept { return fd_; }

  // 0 is a valid descriptor (standard input), so "do I own something?" means >= 0, not != 0.
  explicit operator bool() const noexcept { return fd_ >= 0; }

  // Give up ownership without closing. The caller must now close the descriptor.
  int release() noexcept { return std::exchange(fd_, -1); }

  // Close what we own, then own `fd` instead.
  void reset(int fd = -1) noexcept {
    const int old = std::exchange(fd_, fd);
    // close() is never retried: on Linux the descriptor is gone even when close() reports EINTR,
    // so a retry could close a descriptor that another thread has just opened.
    if (old >= 0 && old != fd) ::close(old);
  }

 private:
  int fd_;
};

}  // namespace nk
