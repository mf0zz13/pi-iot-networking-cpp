// Tests for TODO 1: nk::throw_errno.
#include <fcntl.h>
#include <unistd.h>
#include <cerrno>
#include <nktest.hpp>
#include <optional>
#include <string>
#include <system_error>

#include "nk/error.hpp"

// Sets errno, calls throw_errno and hands back the exception it threw.
std::system_error caught(int error, const std::string& what) {
  errno = error;
  try {
    nk::throw_errno(what);
  } catch (const std::system_error& e) {
    return e;
  } catch (const std::exception& e) {
    throw nktest::Failure{std::string("throw_errno must throw a std::system_error. It threw "
                                      "something else, with the text: ") + e.what()};
  }
}

TEST_CASE("throws std::system_error with the errno value inside") {
  const std::system_error e = caught(EACCES, "open config");
  CHECK_EQ(e.code().value(), EACCES);
  CHECK_EQ(caught(ENOSPC, "write log").code().value(), ENOSPC);
}

TEST_CASE("uses std::generic_category, so codes compare with std::errc names") {
  const std::system_error e = caught(ENOENT, "open config");
  CHECK_EQ(std::string(e.code().category().name()), "generic");
  CHECK(e.code() == std::errc::no_such_file_or_directory);
}

TEST_CASE("the message holds your text and the system's explanation") {
  const std::string message = caught(ENOENT, "open /etc/sentinel.conf").what();
  CHECK_EQ(message, "open /etc/sentinel.conf: No such file or directory");
}

TEST_CASE("works after a real system call that failed") {
  std::optional<int> code;
  try {
    if (open("/no/such/file", O_RDONLY) < 0) nk::throw_errno("open");
  } catch (const std::system_error& e) {
    code = e.code().value();
  }
  CHECK(code.has_value());
  CHECK_EQ(*code, ENOENT);
}

TEST_MAIN()
