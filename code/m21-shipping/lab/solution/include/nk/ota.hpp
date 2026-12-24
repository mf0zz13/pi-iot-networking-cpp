// M21 — Updating a device you cannot reach. Two separate questions:
//   Is this update really from us?   → verify_ed25519, then sha256_hex
//   How do we switch without ever being half-switched?   → activate_release
//
// Directory layout (systemd starts BASE/current/sentinel):
//   BASE/releases/1.0.0/…
//   BASE/releases/1.1.0/…
//   BASE/current  → releases/1.1.0      a symbolic link: this is the switch
//   BASE/previous → releases/1.0.0      the way back
//
// The order for an update: check the signature of the manifest BEFORE parsing it, download, compare
// the SHA-256 with the manifest, unpack into releases/VERSION, activate, restart.
#pragma once
#include <fcntl.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <unistd.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/json.hpp"
#include "nk/spool.hpp"  // fsync_directory
#include "nk/unique_fd.hpp"

namespace nk {

// The SHA-256 of the data as 64 lower-case hex digits, the way the sha256sum command prints it.
inline std::string sha256_hex(ByteView data) {
  unsigned char digest[EVP_MAX_MD_SIZE];
  unsigned int length = 0;
  if (EVP_Digest(data.data(), data.size(), digest, &length, EVP_sha256(), nullptr) != 1)
    throw std::runtime_error("SHA-256 failed");
  std::string text;
  for (unsigned int i = 0; i < length; ++i) {
    char hex[3];
    std::snprintf(hex, sizeof hex, "%02x", digest[i]);
    text += hex;
  }
  return text;
}

// True only if `signature` was made over exactly this data by the private key that belongs to
// public_key_pem. An unusable public key throws std::runtime_error: that is our own mistake, not a
// bad update, and calling it "bad signature" would send you looking in the wrong place.
inline bool verify_ed25519(const std::string& public_key_pem, ByteView data, ByteView signature) {
  // OpenSSL queues its errors per thread. Left there, a failure in here would later look like an
  // error of some unrelated TLS connection.
  struct ErrorCleaner {
    ~ErrorCleaner() { ERR_clear_error(); }
  } cleaner;

  const std::unique_ptr<BIO, decltype(&BIO_free)> pem(
      BIO_new_mem_buf(public_key_pem.data(), static_cast<int>(public_key_pem.size())), &BIO_free);
  if (!pem) throw std::runtime_error("cannot read the public key");
  const std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> key(
      PEM_read_bio_PUBKEY(pem.get(), nullptr, nullptr, nullptr), &EVP_PKEY_free);
  if (!key || EVP_PKEY_is_a(key.get(), "ED25519") != 1)
    throw std::runtime_error("not an Ed25519 public key in PEM format");

  const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(),
                                                                        &EVP_MD_CTX_free);
  // The digest argument is null because Ed25519 does its own hashing. For the same reason there is
  // no "update" call: it needs the whole message at once.
  if (!context || EVP_DigestVerifyInit(context.get(), nullptr, nullptr, nullptr, key.get()) != 1)
    throw std::runtime_error("cannot start the signature check");
  // Compare with 1: errors are 0 OR negative, and a negative number would count as true.
  return EVP_DigestVerify(context.get(), signature.data(), signature.size(), data.data(),
                          data.size()) == 1;
}

namespace detail {
// A version becomes the name of a directory, so "../../etc" must not get through. We list what is
// allowed rather than what is forbidden: letters, digits, '.', '-', '_', '+', at most 64 of them,
// starting with a letter or digit (which rules out "." and "..").
inline void check_version(std::string_view version) {
  auto is_alnum = [](char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
  };
  auto is_allowed = [&](char c) { return is_alnum(c) || c == '.' || c == '-' || c == '_' || c == '+'; };
  if (version.empty() || version.size() > 64 || !is_alnum(version[0]) ||
      !std::all_of(version.begin(), version.end(), is_allowed))
    throw ParseError("not a valid release version");
}

// The version a link points to, or "" if there is no such link.
inline std::string read_link(const std::filesystem::path& link) {
  std::error_code error;
  const auto target = std::filesystem::read_symlink(link, error);
  if (error == std::errc::no_such_file_or_directory) return "";
  if (error) throw std::system_error(error, "read link " + link.string());
  return target.filename().string();
}

// Points BASE/name at releases/version. A link cannot be edited, and deleting it first would leave
// a moment with no link at all; a power cut in that moment means a device that never starts again.
// So we make a new link under another name and rename() it over the old one, which is atomic.
inline void point_link(const std::filesystem::path& base, const std::string& name,
                       const std::string& version) {
  const auto temporary = base / ("." + name + ".tmp");
  std::filesystem::remove(temporary);  // may exist from a crash halfway through
  // A relative target, so that the whole BASE directory can be moved.
  std::filesystem::create_symlink("releases/" + version, temporary);
  std::filesystem::rename(temporary, base / name);
  fsync_directory(base.string());
}
}  // namespace detail

struct UpdateManifest {
  std::string version, sha256, url;

  // {"version":"1.2.0","sha256":"<64 lower-case hex digits>","url":"https://…"}
  // Unknown keys are ignored, so that old devices can read the manifests of the future.
  static UpdateManifest parse(std::string_view json) {
    const auto values = parse_flat_json(json);
    auto require = [&](const char* key) {
      const auto found = values.find(key);
      if (found == values.end() || found->second.empty())
        throw ParseError("manifest: missing " + std::string(key));
      return found->second;
    };
    UpdateManifest manifest{require("version"), require("sha256"), require("url")};
    detail::check_version(manifest.version);
    if (manifest.sha256.size() != 64 ||
        manifest.sha256.find_first_not_of("0123456789abcdef") != std::string::npos)
      throw ParseError("manifest: sha256 must be 64 lower-case hex digits");
    return manifest;
  }
};

// The version that BASE/current points to, or "" before the first activation.
inline std::string current_release(const std::string& base_dir) {
  return detail::read_link(std::filesystem::path(base_dir) / "current");
}

// Makes releases/VERSION the current release. It must be unpacked already. The running program
// notices nothing: restart the service to start the new version.
// Throws ParseError for a version that is not a plain name, std::system_error for everything else.
inline void activate_release(const std::string& base_dir, const std::string& version) {
  detail::check_version(version);
  const std::filesystem::path base = base_dir;
  const std::string release = (base / "releases" / version).string();
  const UniqueFd directory(::open(release.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (!directory) throw_errno("open release " + release);

  const std::string old = current_release(base_dir);
  if (old == version) return;  // or `previous` would point at the current release: no way back

  // The files just unpacked may still be only in memory. Get them onto the SD card first, or a
  // power cut could leave us with a link to a release full of empty files.
  if (::syncfs(directory.get()) < 0) throw_errno("sync release " + release);
  // `previous` first. If the power fails between the two lines, `current` is still the old release.
  // The other way round, a rollback could go back two versions instead of one.
  if (!old.empty()) detail::point_link(base, "previous", old);
  detail::point_link(base, "current", version);
}

// Goes back to the release before the last activation. Returns false if there is none. A second
// call also returns false: it does not go forward again to the release that just failed.
inline bool rollback_release(const std::string& base_dir) {
  const std::filesystem::path base = base_dir;
  const std::string previous = detail::read_link(base / "previous");
  if (previous.empty() || previous == current_release(base_dir)) return false;
  detail::check_version(previous);
  if (!std::filesystem::is_directory(base / "releases" / previous)) return false;
  detail::point_link(base, "current", previous);
  return true;
}

}  // namespace nk
