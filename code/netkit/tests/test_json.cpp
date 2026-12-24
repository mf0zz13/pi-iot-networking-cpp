#include "nk/json.hpp"

#include <limits>

#include "nktest.hpp"
using nk::JsonObject;
using nk::parse_flat_json;

TEST_CASE("builds every kind of value") {
  const std::string text = JsonObject()
                               .add("s", std::string("a"))
                               .add("c", "b")
                               .add("v", std::string_view("c"))
                               .add("t", true)
                               .add("i", -5)
                               .add("u", std::uint64_t{18446744073709551615u})
                               .add("d", 21.5)
                               .add("f", 0.5f)
                               .str();
  CHECK_EQ(text, R"({"s":"a","c":"b","v":"c","t":true,"i":-5,"u":18446744073709551615,"d":21.5,"f":0.5})");
  CHECK_EQ(JsonObject().str(), "{}");
}

TEST_CASE("numbers that JSON cannot express become null") {
  CHECK_EQ(JsonObject().add("x", std::numeric_limits<double>::quiet_NaN()).str(), R"({"x":null})");
  CHECK_EQ(JsonObject().add("x", std::numeric_limits<double>::infinity()).str(), R"({"x":null})");
}

TEST_CASE("escaping keeps text inside its quotes") {
  CHECK_EQ(nk::json_escape("a\"b\\c\n\t\r\x01"), R"(a\"b\\c\n\t\r\u0001)");
  CHECK_EQ(nk::json_escape("21 °C"), "21 °C");
  CHECK_EQ(JsonObject().add("a\"", "x\",\"admin\":\"yes").str(), R"({"a\"":"x\",\"admin\":\"yes"})");
}

TEST_CASE("what we write, we can read") {
  std::string nasty;
  for (int i = 0; i < 128; ++i) nasty += static_cast<char>(i);
  nasty += "é€😀";
  const auto map = parse_flat_json(JsonObject().add(nasty, nasty).add("n", 1e-7).str());
  CHECK(map.at(nasty) == nasty);
  CHECK_EQ(std::stod(map.at("n")), 1e-7);
}

TEST_CASE("parses a flat object with any spacing") {
  const auto map = parse_flat_json(
      " {\"led\" : \"red\",\r\n\t\"on\":true , \"level\":-1.5e+3,\"x\":null,\"empty\":\"\"} \n");
  CHECK_EQ(map.size(), 5u);
  CHECK_EQ(map.at("led"), "red");
  CHECK_EQ(map.at("on"), "true");
  CHECK_EQ(map.at("level"), "-1.5e+3");
  CHECK_EQ(map.at("x"), "null");
  CHECK_EQ(map.at("empty"), "");
  CHECK(parse_flat_json("{}").empty());
  CHECK(parse_flat_json(" { } ").empty());
}

TEST_CASE("decodes unicode escapes to UTF-8") {
  CHECK(parse_flat_json(R"({"a":"\u0041\u00e9\u20AC\ud83d\ude00\/"})").at("a") == "Aé€😀/");
}

TEST_CASE("everything else is a ParseError") {
  for (const char* bad : {
           "", " ", "{", "}", "[]", "1", "null", "{\"a\"}", "{\"a\":}", "{\"a\":1,}", "{,}",
           "{\"a\":1 \"b\":2}", "{a:1}", "{\"a\":1}x", "{\"a\":1}{}", "{'a':1}",
           "{\"a\":{}}", "{\"a\":[1]}", "{\"a\":1,\"a\":2}",
           "{\"a\":01}", "{\"a\":+1}", "{\"a\":1.}", "{\"a\":.5}", "{\"a\":1e}", "{\"a\":-}",
           "{\"a\":0x10}", "{\"a\":NaN}", "{\"a\":True}", "{\"a\":tru}",
           "{\"a\":\"x}", "{\"a\":\"x\ny\"}", "{\"a\":\"\\", "{\"a\":\"\\x\"}", "{\"a\":\"\\u12\"}",
           "{\"a\":\"\\u12", "{\"a\":\"\\ud83d\"}", "{\"a\":\"\\ude00\"}", "{\"a\":\"\\ud83d\\u0041\"}",
       }) {
    bool refused = false;
    try {
      parse_flat_json(bad);
    } catch (const nk::ParseError&) {
      refused = true;
    }
    if (!refused) throw nktest::Failure{std::string("accepted: ") + bad};
  }
}

TEST_CASE("every possible cut of a message is refused cleanly") {
  const std::string whole = R"({"led":"r\u00e9d","on":true,"level":-1.5e3})";
  for (std::size_t n = 0; n < whole.size(); ++n) {
    CHECK_THROWS(parse_flat_json(whole.substr(0, n)), nk::ParseError);
  }
}

TEST_MAIN()
