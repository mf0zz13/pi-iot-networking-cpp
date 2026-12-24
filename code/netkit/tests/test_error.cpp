#include "nk/error.hpp"
#include "nktest.hpp"

TEST_CASE("throw_errno carries the errno value and the message") {
  errno = ENOENT;
  try {
    nk::throw_errno("open config");
  } catch (const std::system_error& e) {
    CHECK_EQ(e.code().value(), ENOENT);
    CHECK(e.code() == std::errc::no_such_file_or_directory);
    CHECK(std::string(e.what()).find("open config") != std::string::npos);
  }
}

TEST_MAIN()
