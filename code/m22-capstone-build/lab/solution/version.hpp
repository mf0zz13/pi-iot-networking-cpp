// GIVEN. Which release is this? Module 21 puts every release into a folder that carries its number:
// /opt/sentinel/releases/1.0.0/sentinel. Anywhere else, the program is a development build.
#pragma once
#include <filesystem>
#include <string>
#include <system_error>

inline std::string program_version() {
  std::error_code failed;
  const auto folder = std::filesystem::read_symlink("/proc/self/exe", failed).parent_path();
  if (failed || folder.parent_path().filename() != "releases") return "dev";
  return folder.filename().string();
}
