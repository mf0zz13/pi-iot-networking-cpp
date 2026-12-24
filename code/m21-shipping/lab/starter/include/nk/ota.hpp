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
  // TODO 4: EVP_Digest() does all the hashing in one call and returns 1 for success:
  //     EVP_Digest(data, size, digest, &length, EVP_sha256(), nullptr)
  //   `digest` is an array of EVP_MAX_MD_SIZE unsigned chars and `length` an unsigned int.
  //   Throw std::runtime_error if it fails. Then write each byte as TWO lower-case hex digits.
  (void)data;   // delete this line
  throw std::logic_error("TODO 4: sha256_hex");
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

  // TODO 5: `key` is loaded and checked. Use it.
  //   - Make an EVP_MD_CTX with EVP_MD_CTX_new(), owned by a unique_ptr with EVP_MD_CTX_free.
  //   - EVP_DigestVerifyInit(context, nullptr, nullptr, nullptr, key). The digest is null because
  //     Ed25519 hashes by itself. If the result is not 1, throw std::runtime_error.
  //   - EVP_DigestVerify(context, signature, its size, data, its size). Return true ONLY for
  //     the result 1.
  (void)data, (void)signature;   // delete this line
  throw std::logic_error("TODO 5: verify_ed25519");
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
  // TODO 6: replace the link without a moment in which there is none.
  //   - The temporary name is BASE/.NAME.tmp. Remove a leftover with std::filesystem::remove.
  //   - std::filesystem::create_symlink(target, temporary) with the target "releases/VERSION".
  //   - std::filesystem::rename it to BASE/NAME, then fsync_directory(BASE).
  (void)base, (void)name, (void)version;   // delete this line
  throw std::logic_error("TODO 6: point_link");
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

  // TODO 7: the switch. Everything above has checked that the release exists.
  //   - If VERSION is current already, return and change nothing.
  //   - ::syncfs(directory.get()): the new files must be on the card before a link names them.
  //     throw_errno if it fails.
  //   - Point `previous` at the old release (if there was one), and AFTER that `current` at the
  //     new one. Use detail::point_link for both.
  throw std::logic_error("TODO 7: activate_release");
}

// Goes back to the release before the last activation. Returns false if there is none. A second
// call also returns false: it does not go forward again to the release that just failed.
inline bool rollback_release(const std::string& base_dir) {
  // TODO 8: the way back.
  //   - detail::read_link gives the version behind BASE/previous, or "".
  //   - Return false, and change nothing, if there is none, if it is the current release already,
  //     or if its directory is gone (std::filesystem::is_directory).
  //   - Check the version, point `current` at it, return true. Leave `previous` alone.
  (void)base_dir;   // delete this line
  throw std::logic_error("TODO 8: rollback_release");
}

}  // namespace nk
