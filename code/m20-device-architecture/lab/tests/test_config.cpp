// Tests for nk/config.hpp (TODO 1 and 2).
#include "nk/config.hpp"

#include "helpers.hpp"

using nk::Config;

namespace {

// The value of a key after parsing, or a text that says what happened instead.
std::string value_in(std::string_view text, const std::string& key) {
  try {
    return Config::parse(text).get(key).value_or("(not set)");
  } catch (const nk::ParseError& problem) {
    return std::string("(ParseError: ") + problem.what() + ")";
  }
}

void same(const std::string& what, const std::string& got, const std::string& expected) {
  require(got == expected, what + "\n        got:      " + got + "\n        expected: " + expected);
}

std::string int_in(const std::string& text) {
  try {
    return std::to_string(Config::parse("n = " + text).get_int("n", 7));
  } catch (const nk::ParseError& problem) {
    return std::string("ParseError: ") + problem.what();
  }
}

}  // namespace

TEST_CASE("TODO 1: key = value, with spaces, tabs and Windows line ends cut off") {
  const std::string text = "broker = mqtt.example.org\n  port=8883  \r\n\tname\t=\ta b\nlast = yes";
  same("plain line", value_in(text, "broker"), "mqtt.example.org");
  same("spaces and \\r around the value", value_in(text, "port"), "8883");
  same("tabs outside, a space inside", value_in(text, "name"), "a b");
  same("the last line has no newline", value_in(text, "last"), "yes");
  same("a key that is not there", value_in(text, "Broker"), "(not set)");
  same("an empty file", value_in("", "broker"), "(not set)");
}

TEST_CASE("TODO 1: empty lines and comments are skipped, and the first = counts") {
  const std::string text =
      "# a comment\n\n   # indented\nurl = http://x/?a=b\nport = 1883 # test\nkey = p#ss\nempty =\n";
  same("only the first '=' separates", value_in(text, "url"), "http://x/?a=b");
  same("comment behind a value", value_in(text, "port"), "1883");
  same("no space before the '#', so it belongs to the value", value_in(text, "key"), "p#ss");
  same("an empty value is a value", value_in(text, "empty"), "");
}

TEST_CASE("TODO 1: a mistake is reported with its line number") {
  same("no '='", value_in("a = 1\nnonsense\n", "a"), "(ParseError: config line 2: expected key = value)");
  same("no key; empty lines count as lines", value_in("\n\n = 5", "a"),
       "(ParseError: config line 3: nothing in front of the =)");
  same("the same key twice", value_in("a = 1\n# x\na = 2", "a"),
       "(ParseError: config line 3: 'a' is already set above)");
}

TEST_CASE("TODO 2: get_int reads whole numbers and refuses everything else") {
  same("42", int_in("42"), "42");
  same("-42", int_in("-42"), "-42");
  CHECK_EQ(Config::parse("a = 1").get_int("missing", 7), 7L);
  for (const std::string bad : {"60s", "4 2", "0x10", "", "1.5", "99999999999999999999"}) {
    same("the value '" + bad + "' must not become a number, and not the default either", int_in(bad),
         "ParseError: config: 'n' should be a whole number, not '" + bad + "'");
  }
}

TEST_CASE("the given functions work with your parse()") {
  const Config config = Config::parse("a = yes\nb = off\nc = maybe");
  CHECK_EQ(config.get_bool("a", false), true);
  CHECK_EQ(config.get_bool("b", true), false);
  CHECK_THROWS(config.get_bool("c", true), nk::ParseError);
  CHECK_EQ(config.require("a"), "yes");
  CHECK_THROWS(config.require("missing"), nk::ParseError);
  CHECK_THROWS(Config::load("/no/such/file"), std::system_error);
}

TEST_MAIN()
