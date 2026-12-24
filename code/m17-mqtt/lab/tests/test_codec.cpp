// The bytes: TODO 1 to 6. No sockets, no broker. Expected bytes are written out by hand here, so
// every TODO can pass on its own.
#include "helpers.hpp"

using std::invalid_argument;

namespace {

// Feeds everything at once and returns the packets, or throws what next() throws.
std::vector<nk::MqttPacket> decode(const Bytes& data) {
  nk::MqttDecoder decoder;
  decoder.feed(data);
  std::vector<nk::MqttPacket> packets;
  while (auto packet = decoder.next()) packets.push_back(*packet);
  return packets;
}

void refused(const Bytes& data, const std::string& why) {
  try {
    decode(data);
  } catch (const ParseError&) {
    return;
  }
  throw nktest::Failure{"next() accepted " + hex(data) + "but should throw ParseError: " + why};
}

void waits(const Bytes& data, const std::string& why) {
  try {
    require(decode(data).empty(), "next() returned a packet for " + hex(data) + "too early: " + why);
  } catch (const ParseError& e) {
    throw nktest::Failure{"next() refused " + hex(data) + "(" + e.what() + "), but should wait: " + why};
  }
}

void matches(bool expected, const std::string& filter, const std::string& topic) {
  if (nk::topic_matches(filter, topic) == expected) return;
  throw nktest::Failure{"filter \"" + filter + "\" and topic \"" + topic + "\" should " +
                        (expected ? "match" : "NOT match")};
}

}  // namespace

TEST_CASE("TODO 1: lengths that fit into one byte") {
  same_bytes("length 0", nk::encode_remaining_length(0), {0x00});
  same_bytes("length 127", nk::encode_remaining_length(127), {0x7F});
}

TEST_CASE("TODO 1: longer lengths, lowest 7 bits first") {
  same_bytes("length 128", nk::encode_remaining_length(128), {0x80, 0x01});
  same_bytes("length 321", nk::encode_remaining_length(321), {0xC1, 0x02});
  same_bytes("length 16383", nk::encode_remaining_length(16'383), {0xFF, 0x7F});
  same_bytes("length 16384", nk::encode_remaining_length(16'384), {0x80, 0x80, 0x01});
  same_bytes("the longest length", nk::encode_remaining_length(268'435'455), {0xFF, 0xFF, 0xFF, 0x7F});
  CHECK_THROWS(nk::encode_remaining_length(268'435'456), invalid_argument);
}

TEST_CASE("TODO 2: the smallest CONNECT") {
  same_bytes("CONNECT", nk::encode_connect(options("a", 60s)),
             {0x10, 13, 0, 4, 'M', 'Q', 'T', 'T', 4, 0x02, 0, 60, 0, 1, 'a'});
}

TEST_CASE("TODO 2: CONNECT with a will, a user name and a password") {
  MqttOptions full = options("a", 300s);
  full.clean_session = false;
  full.username = "u";
  full.password = "p";
  full.will = MqttMessage{"w", bytes("x"), 1, true};
  same_bytes("CONNECT", nk::encode_connect(full),
             {0x10, 25, 0, 4, 'M', 'Q', 'T', 'T', 4, 0xEC, 0x01, 0x2C, 0, 1, 'a',
              0, 1, 'w', 0, 1, 'x', 0, 1, 'u', 0, 1, 'p'});
  full.password = "";
  full.will->qos = 0;
  full.will->retain = false;
  same_bytes("CONNECT without a password", nk::encode_connect(full),
             {0x10, 22, 0, 4, 'M', 'Q', 'T', 'T', 4, 0x84, 0x01, 0x2C, 0, 1, 'a',
              0, 1, 'w', 0, 1, 'x', 0, 1, 'u'});
}

TEST_CASE("TODO 3: PUBLISH with QoS 0 has no packet id") {
  same_bytes("PUBLISH", nk::encode_publish({"t", bytes("hi")}, 9), {0x30, 5, 0, 1, 't', 'h', 'i'});
  same_bytes("retained PUBLISH", nk::encode_publish({"t", {}, 0, true}, 0), {0x31, 3, 0, 1, 't'});
}

TEST_CASE("TODO 3: PUBLISH with QoS 1 has one") {
  same_bytes("PUBLISH", nk::encode_publish({"t", bytes("hi"), 1, true}, 0x102),
             {0x33, 7, 0, 1, 't', 1, 2, 'h', 'i'});
}

TEST_CASE("TODO 4: SUBSCRIBE") {
  same_bytes("SUBSCRIBE", nk::encode_subscribe(3, "a/#", 1),
             {0x82, 8, 0, 3, 0, 3, 'a', '/', '#', 1});
}

TEST_CASE("the encoders still refuse what the standard forbids") {
  CHECK_THROWS(nk::encode_publish({"a/+", {}}, 1), invalid_argument);
  CHECK_THROWS(nk::encode_publish({"", {}}, 1), invalid_argument);
  CHECK_THROWS(nk::encode_publish({"a", {}, 1}, 0), invalid_argument);
  CHECK_THROWS(nk::encode_publish({"a", {}, 2}, 1), invalid_argument);
  CHECK_THROWS(nk::encode_publish({std::string(65'536, 'a'), {}}, 1), invalid_argument);
  CHECK_THROWS(nk::encode_subscribe(0, "a", 0), invalid_argument);
  CHECK_THROWS(nk::encode_subscribe(1, "a/#/b", 0), invalid_argument);
}

TEST_CASE("TODO 5: one whole packet") {
  const auto packets = decode({0x32, 6, 0, 1, 't', 0, 7, 'x'});
  CHECK_EQ(packets.size(), 1u);
  CHECK_EQ(int{packets[0].type}, 3);
  CHECK_EQ(int{packets[0].flags}, 2);
  same_bytes("the body", packets[0].body, {0, 1, 't', 0, 7, 'x'});
  const auto empty = decode({0xD0, 0});
  CHECK_EQ(empty.size(), 1u);
  CHECK(empty[0].body.empty());
}

TEST_CASE("TODO 5: three packets, cut into pieces of every size") {
  Bytes stream{0x30, 0xAD, 0x02, 0, 3, 'a', '/', 'b'};   // a body of 301 bytes
  stream.insert(stream.end(), 296, 'x');
  for (const int byte : {0xD0, 0, 0x40, 2, 0, 7}) stream.push_back(static_cast<std::uint8_t>(byte));
  for (std::size_t step = 1; step <= stream.size(); ++step) {
    nk::MqttDecoder decoder;
    std::vector<nk::MqttPacket> packets;
    for (std::size_t at = 0; at < stream.size(); at += step) {
      decoder.feed(nk::ByteView(stream).subspan(at, std::min(step, stream.size() - at)));
      while (auto packet = decoder.next()) packets.push_back(*packet);
    }
    require(packets.size() == 3, "fed in pieces of " + std::to_string(step) + " bytes, " +
                                     std::to_string(packets.size()) + " packets came out instead of 3");
    CHECK_EQ(packets[0].body.size(), 301u);
    CHECK_EQ(int{packets[1].type}, 13);
    same_bytes("the body of the third packet", packets[2].body, {0, 7});
  }
}

TEST_CASE("TODO 5: an incomplete packet is no error") {
  waits({0x30}, "the length has not arrived");
  waits({0x30, 0x80}, "the length goes on");
  waits({0x30, 0xFF, 0xFF}, "the length goes on");
  waits({0x30, 5, 0, 1, 't'}, "the body is not complete");
  waits({0x30, 0x80, 0x80, 0x40}, "exactly 1 MiB is still allowed");
}

TEST_CASE("TODO 5: nonsense is refused before the body arrives") {
  refused({0x30, 0xFF, 0xFF, 0xFF, 0xFF}, "the 4th length byte must be the last one");
  refused({0x30, 0x81, 0x80, 0x40}, "one byte more than 1 MiB");
  refused({0x30, 0xFF, 0xFF, 0xFF, 0x7F}, "256 MB");
  refused({0xF0, 5}, "there is no packet type 15 in version 3.1.1");
  refused({0x21, 2}, "CONNACK must not have flags");
}

TEST_CASE("TODO 6: exact topics and '+'") {
  matches(true, "a/b", "a/b");
  matches(false, "a/b", "a/B");
  matches(false, "a/b", "a");
  matches(false, "a", "a/b");
  matches(false, "sentinel/bench-1", "sentinel/bench-10");
  matches(true, "a/+/c", "a/b/c");
  matches(false, "a/+/c", "a/b/d");
  matches(false, "a/+", "a/b/c");
  matches(false, "a/+", "a");
  matches(true, "a/+", "a/");
  matches(true, "+/+", "/a");
  matches(false, "+", "/a");
}

TEST_CASE("TODO 6: '#'") {
  matches(true, "#", "a/b/c");
  matches(true, "a/#", "a/b/c");
  matches(true, "a/#", "a");
  matches(false, "a/#", "ab");
  matches(false, "a/b/#", "a");
  matches(true, "+/b/#", "a/b/c/d");
}

TEST_CASE("TODO 6: broker topics and bad filters") {
  matches(false, "#", "$SYS/x");
  matches(false, "+/x", "$SYS/x");
  matches(true, "$SYS/#", "$SYS/x");
  matches(false, "a/#/c", "a/b/c");
  matches(false, "a+", "ab");
}

TEST_MAIN()
