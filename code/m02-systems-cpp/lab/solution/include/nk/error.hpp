// M02 — turn "a system call failed" into a C++ exception.
#pragma once
#include <cerrno>
#include <string>
#include <system_error>

namespace nk {

// Call this immediately after a system call fails. It reads errno, and almost any other
// library call in between (even printing) is allowed to overwrite errno.
[[noreturn]] inline void throw_errno(const std::string& what) {
  throw std::system_error(errno, std::generic_category(), what);
}

}  // namespace nk
