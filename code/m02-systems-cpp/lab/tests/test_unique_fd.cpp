// Tests for TODO 2 to 7: nk::UniqueFd.
//
// This program brings its own close(). It really closes, and it also writes down every call,
// so a test can say exactly which descriptor was closed, how often, and which was forgotten.
#include <fcntl.h>
#include <sys/syscall.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <nktest.hpp>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#include "nk/unique_fd.hpp"

static std::vector<int> closed;          // every number handed to close(), in order
static bool close_reports_eintr = false;  // make the next close() claim it was interrupted

extern "C" int close(int fd) {
  closed.push_back(fd);
  const long result = syscall(SYS_close, fd);
  if (close_reports_eintr) {
    close_reports_eintr = false;
    errno = EINTR;
    return -1;
  }
  return static_cast<int>(result);
}

static void expect(bool ok, const std::string& message) {
  if (!ok) throw nktest::Failure{message};
}

static int open_null() {
  const int fd = open("/dev/null", O_RDONLY);
  expect(fd >= 0, "could not open /dev/null");
  return fd;
}

static auto times_closed(int fd) { return std::count(closed.begin(), closed.end(), fd); }

static void expect_open(int fd, const std::string& when) {
  expect(times_closed(fd) == 0, "descriptor " + std::to_string(fd) + " was closed " + when +
                                    ", but it should still be open");
}

static void expect_closed_once(int fd, const std::string& when) {
  const auto n = times_closed(fd);
  expect(n != 0, "descriptor " + std::to_string(fd) + " was not closed " + when + " (a leak)");
  expect(n == 1, "descriptor " + std::to_string(fd) + " was closed " + std::to_string(n) +
                     " times " + when + ". Does more than one object think it is the owner?");
}

static void start() {
  closed.clear();
  close_reports_eintr = false;
}

// Runs `action` and returns how often it closed descriptor 0. The real standard input is put aside
// before, and comes back afterwards.
template <class Action>
static auto times_zero_closed_by(Action action) {
  const int real_input = dup(0);
  start();
  action();
  const auto times = times_closed(0);
  if (real_input >= 0) {
    dup2(real_input, 0);
    syscall(SYS_close, real_input);
  }
  return times;
}

TEST_CASE("TODO 2: true when it owns a descriptor, false when it is empty") {
  start();
  expect(!nk::UniqueFd(), "a default UniqueFd is empty, so it must test false");
  nk::UniqueFd fd(open_null());
  expect(static_cast<bool>(fd), "a UniqueFd that owns a descriptor must test true");
}

TEST_CASE("TODO 2 and 3: descriptor 0 is a real descriptor") {
  start();
  nk::UniqueFd zero(0);
  const bool owned = static_cast<bool>(zero);
  const int released = zero.release();  // before any check, so that we never close real input
  expect(owned, "a UniqueFd that owns descriptor 0 must test true: the empty value is -1, not 0");
  CHECK_EQ(released, 0);
}

TEST_CASE("TODO 3: release returns the descriptor, does not close it, and leaves -1") {
  start();
  const int raw = open_null();
  int released = -1;
  {
    nk::UniqueFd fd(raw);
    released = fd.release();
    CHECK_EQ(fd.get(), -1);
  }
  CHECK_EQ(released, raw);
  expect_open(raw, "after release()");
  close(raw);
}

TEST_CASE("TODO 4: reset() closes once and leaves the object empty") {
  start();
  const int raw = open_null();
  nk::UniqueFd fd(raw);
  fd.reset();
  expect_closed_once(raw, "by reset()");
  CHECK_EQ(fd.get(), -1);
  fd.reset();
  expect_closed_once(raw, "after a second reset()");
}

TEST_CASE("TODO 4: reset(other) closes the old descriptor and owns the new one") {
  start();
  const int old_fd = open_null();
  const int new_fd = open_null();
  nk::UniqueFd fd(old_fd);
  fd.reset(new_fd);
  CHECK_EQ(fd.get(), new_fd);
  expect_closed_once(old_fd, "by reset(new)");
  expect_open(new_fd, "by reset(new)");

  const auto closed_zero = times_zero_closed_by([] {
    nk::UniqueFd zero(0);
    zero.reset();
    zero.release();  // whatever reset() did: the destructor must not touch number 0 here
  });
  expect(closed_zero == 1, "reset() did not close descriptor 0: the empty value is -1, not 0");
}

TEST_CASE("TODO 4: reset(get()) keeps the descriptor open") {
  start();
  const int raw = open_null();
  nk::UniqueFd fd(raw);
  fd.reset(fd.get());
  CHECK_EQ(fd.get(), raw);
  expect_open(raw, "by reset(get())");
}

TEST_CASE("TODO 4 and 5: an empty object never calls close()") {
  start();
  {
    nk::UniqueFd fd;
    fd.reset();
    fd.reset(open_null());  // from empty to full: there is still nothing old to close
  }
  expect(times_closed(-1) == 0, "reset() called close(-1): an empty UniqueFd has nothing to close");
  { nk::UniqueFd empty; }
  expect(times_closed(-1) == 0,
         "the destructor called close(-1): an empty UniqueFd has nothing to close");
}

TEST_CASE("TODO 4: close() is called once even when it reports EINTR") {
  start();
  const int raw = open_null();
  nk::UniqueFd fd(raw);
  close_reports_eintr = true;
  fd.reset();
  expect(times_closed(raw) != 0, "descriptor " + std::to_string(raw) + " was not closed (a leak)");
  expect(times_closed(raw) == 1, "close() reported EINTR and was called again. The descriptor is "
                                 "gone after the first call, whatever close() says");
}

TEST_CASE("TODO 5: the descriptor is closed at the end of the scope") {
  start();
  const int raw = open_null();
  {
    nk::UniqueFd fd(raw);
    expect_open(raw, "before the end of the scope");
  }
  expect_closed_once(raw, "at the end of the scope");

  const auto closed_zero = times_zero_closed_by([] { nk::UniqueFd zero(0); });
  expect(closed_zero == 1,
         "the destructor did not close descriptor 0: the empty value is -1, not 0");
}

TEST_CASE("TODO 5: the descriptor is closed when an exception leaves the scope") {
  start();
  const int raw = open_null();
  try {
    nk::UniqueFd fd(raw);
    throw 1;
  } catch (int) {
  }
  expect_closed_once(raw, "while the exception passed through");
}

TEST_CASE("TODO 6: move construction hands over ownership and closes nothing") {
  start();
  const int raw = open_null();
  {
    nk::UniqueFd a(raw);
    nk::UniqueFd b(std::move(a));
    CHECK_EQ(b.get(), raw);
    expect(a.get() == -1, "after the move the source still holds " + std::to_string(a.get()) +
                              ", expected -1. Moving an int only copies it");
    expect_open(raw, "by the move");
  }
  expect_closed_once(raw, "after both objects ended");
}

TEST_CASE("TODO 7: move assignment closes the old descriptor and takes the new one") {
  start();
  const int first = open_null();
  const int second = open_null();
  {
    nk::UniqueFd a(first);
    nk::UniqueFd b(second);
    a = std::move(b);
    CHECK_EQ(a.get(), second);
    CHECK_EQ(b.get(), -1);
    expect_closed_once(first, "by the assignment");
    expect_open(second, "by the assignment");
  }
  expect_closed_once(second, "after both objects ended");

  // An empty source is no exception: the target closes what it owned and is empty afterwards.
  start();
  const int third = open_null();
  nk::UniqueFd full(third);
  nk::UniqueFd empty;
  full = std::move(empty);
  expect(full.get() == -1, "after moving an empty object in, the target still holds " +
                               std::to_string(full.get()) + ", expected -1");
  CHECK_EQ(empty.get(), -1);
  expect_closed_once(third, "by the assignment from an empty object");
}

TEST_CASE("TODO 7: moving an object into itself changes nothing") {
  start();
  const int raw = open_null();
  nk::UniqueFd a(raw);
  nk::UniqueFd& same = a;
  a = std::move(same);
  CHECK_EQ(a.get(), raw);
  expect_open(raw, "by the self-move");
}

TEST_CASE("copying stays impossible, and an int never turns into an owner by accident") {
  expect(!std::is_copy_constructible_v<nk::UniqueFd>, "UniqueFd can be copied; keep = delete");
  expect(!std::is_copy_assignable_v<nk::UniqueFd>, "UniqueFd can be copy-assigned; keep = delete");
  expect(!(std::is_convertible_v<int, nk::UniqueFd>), "keep `explicit` on the constructor");
  expect(!(std::is_convertible_v<nk::UniqueFd, int>), "keep `explicit` on operator bool");
}

TEST_CASE("all together: 100 descriptors in a growing vector, each closed exactly once") {
  start();
  std::vector<int> numbers;
  {
    std::vector<nk::UniqueFd> owners;
    for (int i = 0; i < 100; ++i) {
      numbers.push_back(open_null());
      owners.push_back(nk::UniqueFd(numbers.back()));
    }
    for (const int fd : numbers) expect_open(fd, "while the vector grew");
  }
  for (const int fd : numbers) expect_closed_once(fd, "after the vector ended");
}

TEST_MAIN()
