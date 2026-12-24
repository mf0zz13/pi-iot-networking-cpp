// M02 — a file descriptor that closes itself (RAII).
//
// The functions below are noexcept, so an unfinished one must not throw. Each TODO holds a
// harmless wrong answer instead: the tests will tell you which one is still missing.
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
  ~UniqueFd() {
    // TODO 5: close what we own, if anything. One call is enough: which function already does it?
  }

  UniqueFd(const UniqueFd&) = delete;
  UniqueFd& operator=(const UniqueFd&) = delete;

  // TODO 6: take ownership away from `other`. Replace the -1, then delete the (void) line,
  //         which only keeps the compiler quiet.
  UniqueFd(UniqueFd&& other) noexcept : fd_(-1) {
    (void)other;
  }
  UniqueFd& operator=(UniqueFd&& other) noexcept {
    // TODO 7: close what we own, then take ownership away from `other`.
    //         Moving an object into itself must change nothing.
    (void)other;  // delete this line
    return *this;
  }

  int get() const noexcept { return fd_; }

  // 0 is a valid descriptor (standard input), so "do I own something?" means >= 0, not != 0.
  explicit operator bool() const noexcept {
    // TODO 2: true when this object owns a descriptor.
    return false;
  }

  // Give up ownership without closing. The caller must now close the descriptor.
  int release() noexcept {
    // TODO 3: return the descriptor and leave this object empty.
    return -1;
  }

  // Close what we own, then own `fd` instead.
  void reset(int fd = -1) noexcept {
    // TODO 4: three rules.
    //         An empty object has nothing to close.
    //         reset(get()) changes nothing: it must not close the descriptor it keeps.
    //         Call ::close() once per descriptor and never retry it, even if it reports an error.
    (void)fd;  // delete this line
  }

 private:
  int fd_;
};

}  // namespace nk
