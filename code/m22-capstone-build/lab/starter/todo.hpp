// GIVEN, and only in the starter: writes "TODO 3a: ..." to the log, once, and lets the program carry on.
// That way the device always runs, however much of it is still missing. The tests look for these
// lines. Delete the call when you have written the code. This file and the #include lines may stay.
#pragma once
#include <set>
#include <string>

#include "nk/log.hpp"

inline void todo(const std::string& what) {
  static std::set<std::string> told;
  if (told.insert(what).second) nk::log(nk::LogLevel::Warning, "TODO " + what);
}
