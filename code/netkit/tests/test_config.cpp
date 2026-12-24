#include <nktest.hpp>
#include <unistd.h>

#include <cstdio>

#include "nk/config.hpp"

using namespace nk;

namespace {
// Unwraps a result that must be there. Returns a copy, because CHECK_EQ keeps only a reference and
// *f() would refer into an optional that is already gone.
template <class T> T got(const std::optional<T>& result) { return result.value(); }

std::string error_of(std::string_view text) {
  try { Config::parse(text); } catch (const ParseError& e) { return e.what(); }
  return "(no error)";
}
}  // namespace

TEST_CASE("Config reads keys, comments, spaces and Windows line ends") {
  const auto c = Config::parse(
      "# a comment\n\n  broker = mqtt.example.org  \r\nport=8883 # TLS\n\ttopic\t=\ta b\n"
      "url = http://x/?a=b\npassword = p#ss=1\nempty =\n   # indented\nlast = yes");
  CHECK_EQ(got(c.get("broker")), "mqtt.example.org");
  CHECK_EQ(got(c.get("port")), "8883");
  CHECK_EQ(got(c.get("topic")), "a b");
  CHECK_EQ(got(c.get("url")), "http://x/?a=b");
  CHECK_EQ(got(c.get("password")), "p#ss=1");
  CHECK_EQ(got(c.get("empty")), "");
  CHECK_EQ(got(c.get("last")), "yes");
  CHECK(!c.get("Broker"));
  CHECK(!Config::parse("").get("x"));
}

TEST_CASE("Config reports the line of a mistake") {
  CHECK_EQ(error_of("a = 1\nnonsense\n"), "config line 2: expected key = value");
  CHECK_EQ(error_of("\n\n = 5"), "config line 3: nothing in front of the =");
  CHECK_EQ(error_of("a = 1\nb = 2\na = 3"), "config line 3: 'a' is already set above");
}

TEST_CASE("Config typed getters") {
  const auto c = Config::parse("n = -42\nbig = 99999999999999999999\nbad = 188e\nhex = 0x10\nblank =\n"
                               "t = true\ny = yes\no = on\n1 = 1\nf = false\nno = no\noff = off\n0 = 0\nm = maybe");
  CHECK_EQ(c.get_int("n", 7), -42L);
  CHECK_EQ(c.get_int("missing", 7), 7L);
  for (const char* key : {"big", "bad", "hex", "blank"}) CHECK_THROWS(c.get_int(key, 7), ParseError);
  for (const char* key : {"t", "y", "o", "1"}) CHECK(c.get_bool(key, false));
  for (const char* key : {"f", "no", "off", "0"}) CHECK(!c.get_bool(key, true));
  CHECK(c.get_bool("missing", true));
  CHECK_THROWS(c.get_bool("m", true), ParseError);
  CHECK_EQ(c.get_or("n", "x"), "-42");
  CHECK_EQ(c.get_or("missing", "x"), "x");
  CHECK_EQ(c.require("n"), "-42");
  CHECK_THROWS(c.require("missing"), std::runtime_error);
}

TEST_CASE("Config::load") {
  const std::string path = "/tmp/nk_config_" + std::to_string(::getpid());
  std::ofstream(path) << "name = sentinel\n";
  CHECK_EQ(Config::load(path).require("name"), "sentinel");
  std::remove(path.c_str());
  CHECK_THROWS(Config::load(path), std::system_error);
  CHECK_THROWS(Config::load("/tmp"), std::system_error);  // a directory
}

TEST_MAIN()
