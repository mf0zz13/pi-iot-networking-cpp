// Shared by the tests of this module: a folder that disappears, and keys that exist only in memory.
#pragma once
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <stdlib.h>

#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>

#include "nk/bytes.hpp"

namespace test {
namespace fs = std::filesystem;
using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;

inline Key new_key() { return Key(EVP_PKEY_Q_keygen(nullptr, nullptr, "ED25519"), &EVP_PKEY_free); }

inline std::string public_pem(EVP_PKEY* key) {
  const std::unique_ptr<BIO, decltype(&BIO_free)> out(BIO_new(BIO_s_mem()), &BIO_free);
  PEM_write_bio_PUBKEY(out.get(), key);
  char* data = nullptr;
  const long size = BIO_get_mem_data(out.get(), &data);
  return std::string(data, static_cast<std::size_t>(size));
}

inline nk::Bytes sign(EVP_PKEY* key, nk::ByteView data) {
  const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
  nk::Bytes signature(64);
  std::size_t size = signature.size();
  EVP_DigestSignInit(context.get(), nullptr, nullptr, nullptr, key);
  if (EVP_DigestSign(context.get(), signature.data(), &size, data.data(), data.size()) != 1 || size != 64)
    throw std::runtime_error("the test could not sign");
  return signature;
}

struct TempDir {
  fs::path path;
  TempDir() {
    char name[] = "/tmp/nk_m21_XXXXXX";
    if (::mkdtemp(name) == nullptr) throw std::runtime_error("mkdtemp failed");
    path = name;
  }
  ~TempDir() {
    std::error_code ignored;
    fs::remove_all(path, ignored);
  }
  TempDir(const TempDir&) = delete;
  std::string base() const { return path.string(); }
  void add_release(const std::string& version) const {
    fs::create_directories(path / "releases" / version);
    std::ofstream(path / "releases" / version / "sentinel") << "program " << version;
  }
  // What systemd would start.
  std::string running() const {
    std::ifstream in(path / "current" / "sentinel");
    std::string text;
    std::getline(in, text);
    return text;
  }
  std::string link(const std::string& name) const {
    std::error_code error;
    const auto target = fs::read_symlink(path / name, error);
    return error ? "(no link)" : target.string();
  }
};
}  // namespace test
