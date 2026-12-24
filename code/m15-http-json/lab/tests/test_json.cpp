// Tests for your nk/json.hpp (TODO 8 and 9).
#include <limits>
#include <map>
#include <stdexcept>
#include <string>

#include "nk/json.hpp"
#include "nktest.hpp"

using nk::JsonObject;
using nk::json_escape;
using nk::parse_flat_json;

static void expect_refused(const std::string& text) {
  try {
    parse_flat_json(text);
  } catch (const nk::ParseError&) {
    return;
  }
  throw nktest::Failure{"expected ParseError, but this was accepted: " + text};
}

TEST_CASE("TODO 8: quotes, backslashes and the three named control characters") {
  CHECK_EQ(json_escape("plain text"), "plain text");
  CHECK_EQ(json_escape("3\" shelf"), "3\\\" shelf");
  CHECK_EQ(json_escape("C:\\temp"), "C:\\\\temp");
  CHECK_EQ(json_escape("a\nb\rc\td"), "a\\nb\\rc\\td");
}

TEST_CASE("TODO 8: other control characters become \\u00XX, and é stays é") {
  CHECK_EQ(json_escape("\x01"), "\\u0001");
  CHECK_EQ(json_escape("\x1f"), "\\u001f");
  CHECK_EQ(json_escape(std::string(1, '\0')), "\\u0000");
  CHECK_EQ(json_escape("21 °C é"), "21 °C é");
}

TEST_CASE("TODO 8: the given JsonObject builds valid text with your json_escape") {
  CHECK_EQ(JsonObject().str(), "{}");
  CHECK_EQ(JsonObject().add("name", "a\"b").add("on", true).add("n", -5).add("t", 21.5).str(),
           R"({"name":"a\"b","on":true,"n":-5,"t":21.5})");
  CHECK_EQ(JsonObject().add("x", std::numeric_limits<double>::quiet_NaN()).str(), R"({"x":null})");
}

TEST_CASE("TODO 9: one flat object, all values come back as text") {
  const auto map = parse_flat_json(R"({"led":"red","on":true,"level":-1.5e+3,"x":null,"empty":""})");
  CHECK_EQ(map.size(), 5u);
  CHECK_EQ(map.at("led"), "red");
  CHECK_EQ(map.at("on"), "true");
  CHECK_EQ(map.at("level"), "-1.5e+3");
  CHECK_EQ(map.at("x"), "null");
  CHECK_EQ(map.at("empty"), "");
}

TEST_CASE("TODO 9: space is allowed around every piece, and {} is an object") {
  CHECK_EQ(parse_flat_json(" { \"a\" : 1 ,\r\n\t\"b\" : 2 } \n").size(), 2u);
  CHECK_EQ(parse_flat_json("{}").size(), 0u);
  CHECK_EQ(parse_flat_json(" { } ").size(), 0u);
}

TEST_CASE("TODO 9: anything that is not one flat object is refused") {
  for (const char* bad : {"", " ", "{", "}", "[]", "1", "{\"a\"}", "{\"a\":}", "{\"a\":1,}", "{,}", "{\"a\":1 \"b\":2}",
                          "{a:1}", "{\"a\":1}x", "{\"a\":1}{}", "{\"a\":{}}", "{\"a\":[1]}", "{\"a\":1,\"a\":2}",
                          "{\"a\":1,\"a\":1}", "{\"a\":01}", "{\"a\":tru}"}) {
    expect_refused(bad);
  }
}

TEST_CASE("TODO 9: a message that was cut off anywhere is refused") {
  const std::string whole = R"({"led":"r\u00e9d","on":true})";
  for (std::size_t n = 0; n < whole.size(); ++n) expect_refused(whole.substr(0, n));
}

TEST_CASE("TODO 8+9: what we write, we can read back") {
  std::string nasty;
  for (int i = 0; i < 128; ++i) nasty += static_cast<char>(i);
  nasty += "é€😀";
  const auto map = parse_flat_json(JsonObject().add(nasty, nasty).add("n", 1e-7).str());
  CHECK_EQ(map.size(), 2u);
  CHECK(map.at(nasty) == nasty);
  CHECK_EQ(map.at("n"), "1e-07");
}

TEST_MAIN()
