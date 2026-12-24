// M02 — turn "a system call failed" into a C++ exception.
#pragma once
#include <cerrno>
#include <stdexcept>
#include <string>
#include <system_error>

namespace nk {

// Call this immediately after a system call fails. It reads errno, and almost any other
// library call in between (even printing) is allowed to overwrite errno.
[[noreturn]] inline void throw_errno(const std::string& what) {
  // TODO 1: throw a std::system_error that carries errno, the generic category and `what`.
  throw std::logic_error("TODO 1: throw_errno for " + what);
}

}  // namespace nk
