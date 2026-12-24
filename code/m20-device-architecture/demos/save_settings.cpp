// Two ways to save a settings file, and a judge that says what is left of it.
//   save_settings edit FILE        empty the file and write it again, as fast as possible, for ever
//   save_settings replace FILE     write a temporary file, fsync, rename, for ever
//   save_settings once-edit FILE | once-replace FILE       the same, one time
//   save_settings check FILE       complete, damaged, empty or missing?
#include <fcntl.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <string_view>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

constexpr int kLines = 400;

// All lines of one version carry the same number, so the judge can recognise a mixture.
std::string settings(int version) {
  std::string text;
  for (int i = 0; i < kLines; ++i) {
    text += "limit_" + std::to_string(i) + " = " + std::to_string(version) + "\n";
  }
  return text;
}

void write_all(int fd, std::string_view data) {
  while (!data.empty()) {
    // A small portion at a time, as a program does that writes line by line.
    const ssize_t n = ::write(fd, data.data(), std::min<std::size_t>(data.size(), 512));
    if (n < 0) {
      if (errno == EINTR) continue;
      nk::throw_errno("write");
    }
    data.remove_prefix(static_cast<std::size_t>(n));
  }
}

// What most programs do. O_TRUNC empties the file first.
void edit(const std::string& path, const std::string& text) {
  const nk::UniqueFd fd(::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644));
  if (!fd) nk::throw_errno("open " + path);
  write_all(fd.get(), text);
}

void fsync_directory(const std::string& directory) {
  const nk::UniqueFd fd(::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (!fd) nk::throw_errno("open directory " + directory);
  if (::fsync(fd.get()) < 0) nk::throw_errno("fsync directory " + directory);
}

void replace(const std::string& path, const std::string& text) {
  const std::string temporary = path + ".tmp";
  {
    const nk::UniqueFd fd(::open(temporary.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644));
    if (!fd) nk::throw_errno("open " + temporary);
    write_all(fd.get(), text);                                          // 1. a new file next to it
    if (::fsync(fd.get()) < 0) nk::throw_errno("fsync " + temporary);   // 2. contents on the card
  }
  if (::rename(temporary.c_str(), path.c_str()) < 0) nk::throw_errno("rename");   // 3. swap the name
  const auto parent = std::filesystem::path(path).parent_path();
  fsync_directory(parent.empty() ? "." : parent.string());              // 4. the name on the card
}

std::string judge(const std::string& path) {
  std::ifstream file(path);
  if (!file) return "missing";
  int lines = 0;
  std::string first, version;
  for (std::string line; std::getline(file, line); ++lines) {
    version = line.substr(line.find('=') + 1);
    if (lines == 0) first = version;
    if (version != first) return "damaged";
  }
  if (lines == 0) return "empty";
  return lines == kLines ? "complete" : "damaged";
}

int main(int argc, char** argv) {
  const std::string how = argc == 3 ? argv[1] : "";
  try {
    if (how == "check") {
      std::cout << judge(argv[2]) << "\n";
    } else if (how == "once-edit") {
      edit(argv[2], settings(1));
    } else if (how == "once-replace") {
      replace(argv[2], settings(1));
    } else if (how == "edit" || how == "replace") {
      for (int version = 1;; ++version) {
        how == "edit" ? edit(argv[2], settings(version)) : replace(argv[2], settings(version));
      }
    } else {
      std::cerr << "usage: save_settings edit|replace|once-edit|once-replace|check FILE\n";
      return 2;
    }
  } catch (const std::exception& problem) {
    std::cerr << "save_settings: " << problem.what() << "\n";
    return 1;
  }
}
