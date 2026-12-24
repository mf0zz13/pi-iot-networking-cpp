#include <nktest.hpp>

#include <fstream>

#include "nk/ota.hpp"

using namespace nk;
namespace fs = std::filesystem;

namespace {
using Key = std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)>;

Key new_key() { return Key(EVP_PKEY_Q_keygen(nullptr, nullptr, "ED25519"), &EVP_PKEY_free); }

std::string public_pem(EVP_PKEY* key) {
  const std::unique_ptr<BIO, decltype(&BIO_free)> out(BIO_new(BIO_s_mem()), &BIO_free);
  PEM_write_bio_PUBKEY(out.get(), key);
  char* data = nullptr;
  const long size = BIO_get_mem_data(out.get(), &data);
  return std::string(data, static_cast<std::size_t>(size));
}

Bytes sign(EVP_PKEY* key, ByteView data) {
  const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(), &EVP_MD_CTX_free);
  Bytes signature(64);
  std::size_t size = signature.size();
  EVP_DigestSignInit(context.get(), nullptr, nullptr, nullptr, key);
  if (EVP_DigestSign(context.get(), signature.data(), &size, data.data(), data.size()) != 1 || size != 64)
    throw std::runtime_error("could not sign");
  return signature;
}

struct TempDir {
  fs::path path;
  TempDir() {
    char name[] = "/tmp/nk_ota_XXXXXX";
    if (::mkdtemp(name) == nullptr) throw_errno("mkdtemp");
    path = name;
  }
  ~TempDir() { fs::remove_all(path); }
  std::string base() const { return path.string(); }
  void add(const std::string& version) const {
    fs::create_directories(path / "releases" / version);
    std::ofstream(path / "releases" / version / "version.txt") << version;
  }
  std::string running() const {  // what systemd would start
    std::ifstream in(path / "current" / "version.txt");
    std::string text;
    in >> text;
    return text;
  }
};

const std::string kHash(64, 'a');
std::string manifest(const std::string& version, const std::string& sha, const std::string& rest = "") {
  return "{\"version\":\"" + version + "\",\"sha256\":\"" + sha + "\",\"url\":\"https://example.org/s.tar\"" + rest + "}";
}
}  // namespace

TEST_CASE("sha256_hex known values") {
  CHECK_EQ(sha256_hex({}), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK_EQ(sha256_hex(as_bytes("abc")), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST_CASE("verify_ed25519 accepts only the exact data, signature and key") {
  const Key ours = new_key(), theirs = new_key();
  const std::string pem = public_pem(ours.get());
  const Bytes data = ByteWriter().text("update 1.2.0").take();
  const Bytes signature = sign(ours.get(), data);
  CHECK(verify_ed25519(pem, data, signature));
  CHECK(verify_ed25519(pem, {}, sign(ours.get(), {})));
  CHECK(!verify_ed25519(pem, as_bytes("update 1.2.1"), signature));
  CHECK(!verify_ed25519(public_pem(theirs.get()), data, signature));
  CHECK(!verify_ed25519(pem, data, sign(theirs.get(), data)));
  CHECK(!verify_ed25519(pem, data, {}));
  CHECK(!verify_ed25519(pem, data, ByteView(signature).first(63)));
  Bytes longer = signature;
  longer.push_back(0);
  CHECK(!verify_ed25519(pem, data, longer));
  for (std::size_t i = 0; i < signature.size(); ++i) {
    Bytes bad = signature;
    bad[i] ^= 1;
    CHECK(!verify_ed25519(pem, data, bad));
  }
  CHECK_EQ(ERR_peek_error(), 0ul);  // nothing left behind to confuse TLS
}

TEST_CASE("verify_ed25519 with RFC 8032 test vector 2") {
  const std::string pem = "-----BEGIN PUBLIC KEY-----\nMCowBQYDK2VwAyEAPUAXw+hDiVqStwqnTRt+vJyYLM8uxJaMwM1V8Sr0Zgw=\n-----END PUBLIC KEY-----\n";
  const Bytes signature{
      0x92, 0xa0, 0x09, 0xa9, 0xf0, 0xd4, 0xca, 0xb8, 0x72, 0x0e, 0x82, 0x0b, 0x5f, 0x64, 0x25, 0x40,
      0xa2, 0xb2, 0x7b, 0x54, 0x16, 0x50, 0x3f, 0x8f, 0xb3, 0x76, 0x22, 0x23, 0xeb, 0xdb, 0x69, 0xda,
      0x08, 0x5a, 0xc1, 0xe4, 0x3e, 0x15, 0x99, 0x6e, 0x45, 0x8f, 0x36, 0x13, 0xd0, 0xf1, 0x1d, 0x8c,
      0x38, 0x7b, 0x2e, 0xae, 0xb4, 0x30, 0x2a, 0xee, 0xb0, 0x0d, 0x29, 0x16, 0x12, 0xbb, 0x0c, 0x00};
  CHECK(verify_ed25519(pem, Bytes{0x72}, signature));
}

TEST_CASE("verify_ed25519: an unusable key is an exception, not a bad signature") {
  const Key ec(EVP_PKEY_Q_keygen(nullptr, nullptr, "EC", "P-256"), &EVP_PKEY_free);
  CHECK_THROWS(verify_ed25519("not a key", {}, Bytes(64)), std::runtime_error);
  CHECK_THROWS(verify_ed25519("", {}, Bytes(64)), std::runtime_error);
  CHECK_THROWS(verify_ed25519(public_pem(ec.get()), {}, Bytes(64)), std::runtime_error);
  CHECK_EQ(ERR_peek_error(), 0ul);
}

TEST_CASE("UpdateManifest::parse") {
  const auto m = UpdateManifest::parse(manifest("1.2.0-rc_1+b7", kHash, ",\"size\":123"));
  CHECK_EQ(m.version, "1.2.0-rc_1+b7");
  CHECK_EQ(m.sha256, kHash);
  CHECK_EQ(m.url, "https://example.org/s.tar");
  CHECK_THROWS(UpdateManifest::parse("{}"), ParseError);
  CHECK_THROWS(UpdateManifest::parse("not json"), ParseError);
  CHECK_THROWS(UpdateManifest::parse("{\"version\":\"1\",\"sha256\":\"" + kHash + "\"}"), ParseError);
  for (const std::string& bad : {std::string(""), std::string("."), std::string(".."), std::string("../../etc"),
                                 std::string("a/b"), std::string("/etc"), std::string(".hidden"), std::string("-rf"),
                                 std::string("1 0"), std::string("1\\u0000"), std::string(65, '1')})
    CHECK_THROWS(UpdateManifest::parse(manifest(bad, kHash)), ParseError);
  CHECK_THROWS(UpdateManifest::parse(manifest("1", kHash.substr(1))), ParseError);
  CHECK_THROWS(UpdateManifest::parse(manifest("1", std::string(64, 'A'))), ParseError);
  CHECK_THROWS(UpdateManifest::parse(manifest("1", std::string(64, 'g'))), ParseError);
}

TEST_CASE("activate and roll back") {
  TempDir dir;
  dir.add("1.0"); dir.add("1.1"); dir.add("1.2");
  CHECK_EQ(current_release(dir.base()), "");
  CHECK(!rollback_release(dir.base()));
  activate_release(dir.base(), "1.0");
  CHECK_EQ(current_release(dir.base()), "1.0");
  CHECK_EQ(fs::read_symlink(dir.path / "current").string(), "releases/1.0");
  CHECK(!rollback_release(dir.base()));  // nothing before the first
  activate_release(dir.base(), "1.1");
  activate_release(dir.base(), "1.1");   // twice must not lose the way back
  CHECK_EQ(dir.running(), "1.1");
  CHECK(rollback_release(dir.base()));
  CHECK_EQ(dir.running(), "1.0");
  CHECK(!rollback_release(dir.base()));  // not forward to 1.1 again
  activate_release(dir.base(), "1.2");
  CHECK_EQ(dir.running(), "1.2");
  CHECK(rollback_release(dir.base() + "/"));
  CHECK_EQ(current_release(dir.base()), "1.0");
  for (const auto& entry : fs::directory_iterator(dir.path)) CHECK(!entry.path().string().ends_with(".tmp"));
}

TEST_CASE("activation refuses what it cannot trust, and changes nothing") {
  TempDir dir;
  dir.add("1.0");
  activate_release(dir.base(), "1.0");
  fs::create_directory(dir.path / "evil");
  for (const char* bad : {"../evil", "..", "", "a/b", "/tmp"}) CHECK_THROWS(activate_release(dir.base(), bad), ParseError);
  CHECK_THROWS(activate_release(dir.base(), "9.9"), std::system_error);  // not unpacked
  std::ofstream(dir.path / "releases" / "2.0") << "a file, not a directory";
  CHECK_THROWS(activate_release(dir.base(), "2.0"), std::system_error);
  CHECK_EQ(current_release(dir.base()), "1.0");
}

TEST_CASE("leftovers of a crash, and a previous release that was deleted") {
  TempDir dir;
  dir.add("1.0"); dir.add("1.1");
  fs::create_symlink("releases/half", dir.path / ".current.tmp");
  activate_release(dir.base(), "1.0");
  activate_release(dir.base(), "1.1");
  CHECK_EQ(dir.running(), "1.1");
  fs::remove_all(dir.path / "releases" / "1.0");
  CHECK(!rollback_release(dir.base()));
  CHECK_EQ(dir.running(), "1.1");
}

TEST_MAIN()
