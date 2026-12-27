#include <nktest.hpp>
#include <openssl/err.h>

#include <atomic>
#include <chrono>
#include <thread>

#include "helpers.hpp"
#include "nk/ota.hpp"

using namespace nk;
using namespace test;

TEST_CASE("sha256_hex: known values, 64 lower-case digits") {
  CHECK_EQ(sha256_hex({}), "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK_EQ(sha256_hex(as_bytes("abc")), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
}

TEST_CASE("verify_ed25519: true for exactly our data, our signature and our key") {
  const Key ours = new_key(), theirs = new_key();
  const std::string pem = public_pem(ours.get());
  const Bytes data = ByteWriter().text("update 1.2.0").take();
  const Bytes signature = sign(ours.get(), data);
  CHECK(verify_ed25519(pem, data, signature));
  CHECK(!verify_ed25519(pem, as_bytes("update 1.2.1"), signature));
  CHECK(!verify_ed25519(public_pem(theirs.get()), data, signature));
  CHECK(!verify_ed25519(pem, data, sign(theirs.get(), data)));
}

TEST_CASE("verify_ed25519: a damaged or shortened signature is false, not an exception") {
  const Key ours = new_key();
  const std::string pem = public_pem(ours.get());
  const Bytes data = ByteWriter().text("update 1.2.0").take();
  const Bytes signature = sign(ours.get(), data);
  CHECK(!verify_ed25519(pem, data, {}));
  CHECK(!verify_ed25519(pem, data, ByteView(signature).first(63)));
  for (const std::size_t i : {0u, 31u, 32u, 63u}) {
    Bytes bad = signature;
    bad[i] ^= 1;
    CHECK(!verify_ed25519(pem, data, bad));
  }
  CHECK_EQ(ERR_peek_error(), 0ul);  // nothing left behind to confuse TLS
}

TEST_CASE("activate_release: current -> releases/VERSION, previous -> the one before") {
  const TempDir dir;
  dir.add_release("1.0.0");
  dir.add_release("1.1.0");
  CHECK_EQ(current_release(dir.base()), "");
  activate_release(dir.base(), "1.0.0");
  CHECK_EQ(dir.link("current"), "releases/1.0.0");
  CHECK_EQ(dir.link("previous"), "(no link)");
  activate_release(dir.base(), "1.1.0");
  CHECK_EQ(dir.link("current"), "releases/1.1.0");
  CHECK_EQ(dir.link("previous"), "releases/1.0.0");
  CHECK_EQ(dir.running(), "program 1.1.0");
}

TEST_CASE("activate_release: activating the current release again keeps the way back") {
  const TempDir dir;
  dir.add_release("1.0.0");
  dir.add_release("1.1.0");
  activate_release(dir.base(), "1.0.0");
  activate_release(dir.base(), "1.1.0");
  activate_release(dir.base(), "1.1.0");
  CHECK_EQ(dir.link("previous"), "releases/1.0.0");
}

TEST_CASE("activate_release: a release that is not there changes nothing") {
  const TempDir dir;
  dir.add_release("1.0.0");
  activate_release(dir.base(), "1.0.0");
  CHECK_THROWS(activate_release(dir.base(), "9.9.9"), std::system_error);
  CHECK_THROWS(activate_release(dir.base(), "../evil"), ParseError);
  CHECK_EQ(dir.link("current"), "releases/1.0.0");
}

TEST_CASE("the link is replaced with rename(): a reader never finds it missing") {
  const TempDir dir;
  dir.add_release("1.0.0");
  dir.add_release("1.1.0");
  activate_release(dir.base(), "1.0.0");
  std::atomic<bool> done{false};
  std::atomic<int> missing{0};
  std::thread reader([&] {
    while (!done) {
      std::error_code error;
      const auto target = fs::read_symlink(dir.path / "current", error);
      if (error || target.empty()) ++missing;
      // Valgrind runs one thread at a time. Without this pause the main thread would hardly get a turn.
      std::this_thread::sleep_for(std::chrono::microseconds(10));
    }
  });
  try {
    for (int i = 0; i < 300; ++i) activate_release(dir.base(), i % 2 ? "1.0.0" : "1.1.0");
  } catch (...) { done = true; reader.join(); throw; }
  done = true;
  reader.join();
  if (missing > 0) throw nktest::Failure{"BASE/current was missing " + std::to_string(missing.load()) +
                                         " times while it was switched; a power cut there leaves no release"};
}

TEST_CASE("a leftover temporary link from a crash is no obstacle, and none is left behind") {
  const TempDir dir;
  dir.add_release("1.0.0");
  fs::create_symlink("releases/half", dir.path / ".current.tmp");
  activate_release(dir.base(), "1.0.0");
  CHECK_EQ(dir.running(), "program 1.0.0");
  CHECK_EQ(dir.link(".current.tmp"), "(no link)");
}

TEST_CASE("activate_release writes previous first: if that fails, current is untouched") {
  const TempDir dir;
  dir.add_release("1.0.0");
  dir.add_release("1.1.0");
  activate_release(dir.base(), "1.0.0");
  fs::create_directories(dir.path / ".previous.tmp" / "in the way");  // makes the first step fail
  CHECK_THROWS(activate_release(dir.base(), "1.1.0"), std::system_error);
  CHECK_EQ(dir.link("current"), "releases/1.0.0");
}

TEST_CASE("rollback_release: one step back, once") {
  const TempDir dir;
  for (const char* version : {"1.0.0", "1.1.0", "1.2.0"}) dir.add_release(version);
  CHECK(!rollback_release(dir.base()));
  activate_release(dir.base(), "1.0.0");
  CHECK(!rollback_release(dir.base()));
  activate_release(dir.base(), "1.1.0");
  CHECK(rollback_release(dir.base()));
  CHECK_EQ(dir.link("current"), "releases/1.0.0");
  CHECK(!rollback_release(dir.base()));  // not forward to 1.1.0 again
  CHECK_EQ(dir.link("current"), "releases/1.0.0");
}

TEST_CASE("rollback_release: false if the previous release was deleted") {
  const TempDir dir;
  dir.add_release("1.0.0");
  dir.add_release("1.1.0");
  activate_release(dir.base(), "1.0.0");
  activate_release(dir.base(), "1.1.0");
  fs::remove_all(dir.path / "releases" / "1.0.0");
  CHECK(!rollback_release(dir.base()));
  CHECK_EQ(dir.link("current"), "releases/1.1.0");
}

TEST_MAIN()
