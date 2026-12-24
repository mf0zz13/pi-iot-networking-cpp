#include "nk/unique_fd.hpp"

#include <fcntl.h>

#include <type_traits>

#include "nktest.hpp"

static bool is_open(int fd) { return ::fcntl(fd, F_GETFD) != -1; }
static int open_null() { return ::open("/dev/null", O_RDONLY | O_CLOEXEC); }

static_assert(!std::is_copy_constructible_v<nk::UniqueFd>);
static_assert(!std::is_copy_assignable_v<nk::UniqueFd>);
static_assert(std::is_nothrow_move_constructible_v<nk::UniqueFd>);
static_assert(!std::is_convertible_v<int, nk::UniqueFd>);

TEST_CASE("closes at the end of the scope") {
  int raw = -1;
  {
    nk::UniqueFd fd(open_null());
    raw = fd.get();
    CHECK(fd);
    CHECK(is_open(raw));
  }
  CHECK(!is_open(raw));
}

TEST_CASE("empty by default, and descriptor 0 counts as owned") {
  CHECK(!nk::UniqueFd());
  nk::UniqueFd zero(0);
  CHECK(static_cast<bool>(zero));
  CHECK_EQ(zero.release(), 0);
  CHECK(!zero);
}

TEST_CASE("moving hands over ownership") {
  nk::UniqueFd a(open_null());
  const int raw = a.get();
  nk::UniqueFd b(std::move(a));
  CHECK(!a);
  CHECK_EQ(b.get(), raw);
  nk::UniqueFd c(open_null());
  const int old = c.get();
  c = std::move(b);
  CHECK(!is_open(old));
  CHECK_EQ(c.get(), raw);
  CHECK(is_open(raw));
}

TEST_CASE("self-move and reset to the same descriptor keep it open") {
  nk::UniqueFd a(open_null());
  nk::UniqueFd& same = a;
  a = std::move(same);
  CHECK(is_open(a.get()));
  a.reset(a.get());
  CHECK(is_open(a.get()));
}

TEST_CASE("release does not close, reset does") {
  nk::UniqueFd a(open_null());
  const int raw = a.release();
  CHECK(is_open(raw));
  a.reset(raw);
  a.reset();
  CHECK(!is_open(raw));
}

TEST_MAIN()
