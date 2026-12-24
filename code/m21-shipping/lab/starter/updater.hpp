// What the updater does, without the command line around it. nk/ota.hpp has the tools; this file
// puts them in a safe order and adds the one rule a signature cannot give us: no old releases.
#pragma once
#include <fcntl.h>
#include <unistd.h>

#include <array>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ota.hpp"
#include "nk/spool.hpp"  // fsync_directory
#include "nk/unique_fd.hpp"

// The update was understood, and we say no. The device keeps what it has.
struct UpdateRefused : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// Fetches what is behind a URL. A parameter, so that the tests need no network.
using Download = std::function<nk::Bytes(const std::string& url)>;

// Given. Exactly three numbers, "1.10.0" -> {1, 10, 0}. std::array compares from left to right, so
// {1, 10, 0} > {1, 9, 0}. As text, "1.10.0" would be smaller than "1.9.0".
using Version = std::array<unsigned, 3>;
inline Version parse_version(std::string_view text) {
  Version version{};
  const char* position = text.data();
  const char* const end = text.data() + text.size();
  for (std::size_t i = 0; i < version.size(); ++i) {
    if (i > 0) {
      if (position == end || *position != '.') throw nk::ParseError("a version looks like 1.2.3");
      ++position;
    }
    const auto [stopped, error] = std::from_chars(position, end, version[i]);
    if (error != std::errc{}) throw nk::ParseError("a version looks like 1.2.3");
    position = stopped;
  }
  if (position != end) throw nk::ParseError("a version looks like 1.2.3");
  return version;
}

// Given. Puts a small file on the card so that a power cut leaves the old one or the new one:
// temporary file, fsync, rename, fsync the directory (module 20).
inline void write_file_safely(const std::filesystem::path& path, nk::ByteView data, mode_t mode) {
  const std::string temporary = path.string() + ".tmp";
  std::filesystem::remove(temporary);
  nk::UniqueFd fd(::open(temporary.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, mode));
  if (!fd) nk::throw_errno("create " + temporary);
  while (!data.empty()) {
    const ssize_t put = ::write(fd.get(), data.data(), data.size());
    if (put < 0 && errno == EINTR) continue;
    if (put < 0) nk::throw_errno("write " + temporary);
    data = data.subspan(static_cast<std::size_t>(put));
  }
  // open() applied the umask. The service runs as another user and must be able to read this.
  if (::fchmod(fd.get(), mode) < 0) nk::throw_errno("chmod " + temporary);
  if (::fsync(fd.get()) < 0) nk::throw_errno("fsync " + temporary);
  if (::rename(temporary.c_str(), path.c_str()) < 0) nk::throw_errno("rename " + temporary);
  nk::fsync_directory(path.parent_path().string());
}

// Given. The highest version this device has ever run, or "" before the first one. It is the
// larger of BASE/highest and the current release: if the power fails after an activation and
// before remember_highest(), the file is one version behind, but `current` is not.
inline std::string highest_release(const std::string& base_dir) {
  std::string highest;
  std::ifstream(std::filesystem::path(base_dir) / "highest") >> highest;
  const std::string current = nk::current_release(base_dir);
  if (highest.empty()) return current;
  if (current.empty()) return highest;
  return parse_version(current) > parse_version(highest) ? current : highest;
}

// Given. Writes highest_release() to BASE/highest. The number in it never goes down.
inline void remember_highest(const std::string& base_dir) {
  const std::string highest = highest_release(base_dir);
  if (highest.empty()) return;
  write_file_safely(std::filesystem::path(base_dir) / "highest", nk::as_bytes(highest + "\n"), 0644);
}

// Given. Stores the program as BASE/releases/VERSION/sentinel. Nothing runs it yet.
inline void store_release(const std::string& base_dir, const std::string& version,
                          nk::ByteView program) {
  const auto directory = std::filesystem::path(base_dir) / "releases" / version;
  std::filesystem::create_directories(directory);
  std::filesystem::permissions(directory, std::filesystem::perms(0755));
  write_file_safely(directory / "sentinel", program, 0755);
}

// Installs the update that manifest_url describes, and returns its version. The signature is
// expected at manifest_url + ".sig". Throws UpdateRefused if the signature, the version or the
// hash is wrong, and lets other errors pass (a failed download, a version that is not three
// numbers). In all of these cases the current release is unchanged.
inline std::string install_update(const std::string& base_dir, const std::string& public_key_pem,
                                  const std::string& manifest_url, const Download& download) {
  // TODO 9: the update, in the safe order of requirement 14.
  //   - Download the manifest and its signature. Check the signature over the bytes as they came.
  //   - Only then parse the manifest (nk::to_text turns Bytes into text).
  //   - parse_version() of its version, always: it throws if that is not three numbers. Compare
  //     the result with parse_version() of highest_release(). highest_release() may be "": then
  //     there is nothing to compare with.
  //   - Download the program, compare its hash, store it, activate it, remember_highest().
  //   A wrong signature, version or hash: throw UpdateRefused with a reason a person can use.
  (void)base_dir, (void)public_key_pem, (void)manifest_url, (void)download;   // delete this line
  throw std::logic_error("TODO 9: install_update");
}

// Given. Goes back one release. The version we leave stays in BASE/highest, so nobody can offer it
// to us again: a fix must arrive under a new number.
inline bool undo_update(const std::string& base_dir) {
  try {
    remember_highest(base_dir);
  } catch (const std::exception&) {
    // A full card or a damaged file must not keep us on a release that does not work.
  }
  return nk::rollback_release(base_dir);
}
