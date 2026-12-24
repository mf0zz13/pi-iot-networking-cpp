#include <nktest.hpp>

#include <map>

#include "helpers.hpp"
#include "updater.hpp"

using namespace nk;
using namespace test;

namespace {
Bytes bytes_of(const std::string& text) { return ByteWriter().text(text).take(); }

// A web server without a network. It remembers what it was asked for.
struct Shop {
  Key key = new_key();
  std::map<std::string, Bytes> files;
  std::vector<std::string> asked;

  // Publishes a release under /VERSION.json, correctly signed.
  std::string publish(const std::string& version, const std::string& program) {
    const std::string url = "http://shop/" + version + ".json";
    const std::string program_url = "http://shop/sentinel-" + version;
    files[program_url] = bytes_of(program);
    files[url] = bytes_of("{\"version\":\"" + version + "\",\"sha256\":\"" + sha256_hex(as_bytes(program)) +
                          "\",\"url\":\"" + program_url + "\"}");
    files[url + ".sig"] = sign(key.get(), files[url]);
    return url;
  }
  Download download() {
    return [this](const std::string& url) {
      asked.push_back(url);
      const auto found = files.find(url);
      if (found == files.end()) throw std::runtime_error("404 " + url);
      return found->second;
    };
  }
  std::string install(const TempDir& dir, const std::string& url) {
    asked.clear();
    return install_update(dir.base(), public_pem(key.get()), url, download());
  }
};
}  // namespace

TEST_CASE("install_update: a good update becomes current") {
  Shop shop;
  const TempDir dir;
  CHECK_EQ(shop.install(dir, shop.publish("1.0.0", "one")), "1.0.0");
  CHECK_EQ(dir.running(), "one");
  CHECK_EQ(shop.install(dir, shop.publish("1.1.0", "two")), "1.1.0");
  CHECK_EQ(dir.running(), "two");
  CHECK_EQ(dir.link("previous"), "releases/1.0.0");
  CHECK_EQ(highest_release(dir.base()), "1.1.0");
}

TEST_CASE("install_update: a changed manifest is refused BEFORE it is parsed") {
  Shop shop;
  const TempDir dir;
  shop.install(dir, shop.publish("1.0.0", "one"));
  const std::string url = shop.publish("1.1.0", "two");
  shop.files[url] = bytes_of("this is not JSON at all");
  // UpdateRefused is right. A ParseError means that a stranger's bytes reached the JSON parser.
  CHECK_THROWS(shop.install(dir, url), UpdateRefused);
  CHECK_EQ(dir.running(), "one");
}

TEST_CASE("install_update: a manifest signed with another key is refused") {
  Shop shop, stranger;
  const TempDir dir;
  shop.install(dir, shop.publish("1.0.0", "one"));
  const std::string url = stranger.publish("1.1.0", "evil");
  CHECK_THROWS(install_update(dir.base(), public_pem(shop.key.get()), url, stranger.download()), UpdateRefused);
  CHECK_EQ(dir.running(), "one");
}

TEST_CASE("install_update: an old release is refused although its signature is right") {
  Shop shop;
  const TempDir dir;
  const std::string old = shop.publish("1.0.0", "one");
  shop.install(dir, old);
  shop.install(dir, shop.publish("1.1.0", "two"));
  CHECK_THROWS(shop.install(dir, old), UpdateRefused);
  CHECK_EQ(dir.running(), "two");
  CHECK_EQ(shop.asked.size(), 2u);  // manifest and signature; the program was not downloaded
}

TEST_CASE("install_update: the same version again is refused too") {
  Shop shop;
  const TempDir dir;
  const std::string url = shop.publish("1.0.0", "one");
  shop.install(dir, url);
  CHECK_THROWS(shop.install(dir, url), UpdateRefused);
}

TEST_CASE("install_update: versions are compared as numbers, 1.10.0 is newer than 1.9.0") {
  Shop shop;
  const TempDir dir;
  shop.install(dir, shop.publish("1.9.0", "nine"));
  CHECK_EQ(shop.install(dir, shop.publish("1.10.0", "ten")), "1.10.0");
  CHECK_THROWS(shop.install(dir, shop.publish("1.9.5", "nine and a half")), UpdateRefused);
}

TEST_CASE("install_update: a version that is not three numbers is an error, on an empty device too") {
  Shop shop;
  const TempDir dir;
  // Once "beta" is installed, no version could be compared with it: the device would be stuck.
  CHECK_THROWS(shop.install(dir, shop.publish("beta", "one")), ParseError);
  CHECK_EQ(dir.link("current"), "(no link)");
  CHECK_EQ(shop.asked.size(), 2u);  // the program was not downloaded
  CHECK_EQ(shop.install(dir, shop.publish("1.0.0", "one")), "1.0.0");
}

TEST_CASE("install_update: after a rollback, the release that failed cannot come back") {
  Shop shop;
  const TempDir dir;
  shop.install(dir, shop.publish("1.0.0", "one"));
  const std::string broken = shop.publish("1.1.0", "broken");
  shop.install(dir, broken);
  CHECK(undo_update(dir.base()));
  CHECK_EQ(dir.running(), "one");
  CHECK_THROWS(shop.install(dir, broken), UpdateRefused);
  CHECK_EQ(shop.install(dir, shop.publish("1.1.1", "fixed")), "1.1.1");
  CHECK_EQ(dir.running(), "fixed");
}

TEST_CASE("install_update: a program that does not match the hash is refused") {
  Shop shop;
  const TempDir dir;
  shop.install(dir, shop.publish("1.0.0", "one"));
  const std::string url = shop.publish("1.1.0", "two");
  shop.files["http://shop/sentinel-1.1.0"] = bytes_of("evil");
  CHECK_THROWS(shop.install(dir, url), UpdateRefused);
  CHECK_EQ(dir.running(), "one");
  CHECK_EQ(highest_release(dir.base()), "1.0.0");  // so the good 1.1.0 can still be installed
}

TEST_CASE("install_update: a failed download changes nothing") {
  Shop shop;
  const TempDir dir;
  shop.install(dir, shop.publish("1.0.0", "one"));
  const std::string url = shop.publish("1.1.0", "two");
  shop.files.erase("http://shop/sentinel-1.1.0");
  CHECK_THROWS(shop.install(dir, url), std::runtime_error);
  CHECK_EQ(dir.running(), "one");
}

TEST_MAIN()
