// The idea of a certificate in one page: an authority signs the sentence "this name has this key".
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/x509.h>

#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

#include "nk/bytes.hpp"

// OpenSSL is a C library. Everything it creates has its own free function, and nothing calls it
// for us. As the deleter of a unique_ptr it runs by itself.
struct Free {
  void operator()(EVP_PKEY* key) const { ::EVP_PKEY_free(key); }
  void operator()(EVP_MD_CTX* context) const { ::EVP_MD_CTX_free(context); }
};
using Key = std::unique_ptr<EVP_PKEY, Free>;
using Digest = std::unique_ptr<EVP_MD_CTX, Free>;

void must(int result, const char* what) {
  if (result != 1) throw std::runtime_error(what);
}

Key new_key_pair() {
  Key key(::EVP_EC_gen("P-256"));   // the private half and the public half together
  if (!key) throw std::runtime_error("EVP_EC_gen");
  return key;
}

// The public half as text. This part may be shown to everybody.
std::string public_half(const Key& key) {
  unsigned char* bytes = nullptr;
  const int length = ::i2d_PUBKEY(key.get(), &bytes);   // allocates
  if (length <= 0) throw std::runtime_error("i2d_PUBKEY");
  std::string text;
  for (int i = 0; i < length; ++i) {
    text += "0123456789abcdef"[bytes[i] >> 4];
    text += "0123456789abcdef"[bytes[i] & 0x0F];
  }
  ::OPENSSL_free(bytes);
  return text;
}

// Needs the private half: only the owner of the key can do this.
nk::Bytes sign(const Key& key, const std::string& text) {
  const nk::ByteView data = nk::as_bytes(text);
  const Digest digest(::EVP_MD_CTX_new());
  must(::EVP_DigestSignInit(digest.get(), nullptr, ::EVP_sha256(), nullptr, key.get()), "init");
  std::size_t size = 0;
  must(::EVP_DigestSign(digest.get(), nullptr, &size, data.data(), data.size()), "size");
  nk::Bytes signature(size);
  must(::EVP_DigestSign(digest.get(), signature.data(), &size, data.data(), data.size()), "sign");
  signature.resize(size);
  return signature;
}

// Uses only the public half: everybody can do this.
bool is_genuine(const Key& key, const std::string& text, const nk::Bytes& signature) {
  const nk::ByteView data = nk::as_bytes(text);
  const Digest digest(::EVP_MD_CTX_new());
  must(::EVP_DigestVerifyInit(digest.get(), nullptr, ::EVP_sha256(), nullptr, key.get()), "init");
  const int result = ::EVP_DigestVerify(digest.get(), signature.data(), signature.size(),
                                        data.data(), data.size());
  ::ERR_clear_error();   // "does not match" may leave a note in OpenSSL's error queue
  return result == 1;
}

int main() {
  try {
    const Key authority = new_key_pair();
    const Key server = new_key_pair();
    const Key thief = new_key_pair();

    const std::string sentence = "name=sentinel.local key=" + public_half(server);
    const nk::Bytes signature = sign(authority, sentence);
    std::cout << "sentence:  " << sentence.substr(0, 48) << "...\n";
    std::cout << "signature: " << signature.size() << " bytes\n\n";

    const auto check = [&](const char* what, const std::string& text, const nk::Bytes& seal) {
      std::cout << what << (is_genuine(authority, text, seal) ? "genuine" : "REFUSED") << "\n";
    };
    check("as the authority signed it:       ", sentence, signature);

    const std::string other_key = "name=sentinel.local key=" + public_half(thief);
    check("the thief puts in his own key:    ", other_key, signature);
    check("... and signs that himself:       ", other_key, sign(thief, other_key));

    std::string other_name = sentence;
    other_name[5] = 'S';
    check("one letter of the name changed:   ", other_name, signature);
  } catch (const std::exception& problem) {
    std::cerr << "mini_ca: " << problem.what() << "\n";
    return 1;
  }
}
