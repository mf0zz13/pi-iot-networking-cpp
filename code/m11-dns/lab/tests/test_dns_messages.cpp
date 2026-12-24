// TODO 1 to 6: building and reading messages. No sockets are used here.
#include <signal.h>
#include <unistd.h>

#include <iostream>
#include <random>
#include <string>

#include "nk/dns.hpp"
#include "nktest.hpp"
#include "packets.hpp"

using nk::Bytes;
using nk::ByteView;
using nk::ByteWriter;
using nk::DnsType;
using nk::ParseError;

// A parser that follows pointers in a circle never returns. While a StuckAlarm exists, the kernel
// interrupts the program after five seconds, and we can say what happened.
class StuckAlarm {
 public:
  StuckAlarm() {
    std::cout << std::unitbuf;   // show every line at once, also if the program ends abruptly
    ::signal(SIGALRM, [](int) {
      const char text[] = "  FAIL  the parser did not finish within 5 seconds: it goes round in circles.\n"
                          "        Look at the check on compression pointers (TODO 3).\n";
      const ssize_t ignored = ::write(STDOUT_FILENO, text, sizeof text - 1);
      ::_exit(ignored > 0 ? 1 : 2);
    });
    ::alarm(5);
  }
  ~StuckAlarm() { ::alarm(0); }
  StuckAlarm(const StuckAlarm&) = delete;
  StuckAlarm& operator=(const StuckAlarm&) = delete;
};

// Reads one name that starts at `offset`, and checks that the reader stops at `end`.
std::string name_at(ByteView message, std::size_t offset, std::size_t end) {
  const StuckAlarm alarm;
  nk::ByteReader reader(message);
  reader.bytes(offset);
  const std::string name = nk::detail::read_dns_name(message, reader);
  if (reader.position() != end) {
    throw nktest::Failure{"after the name at offset " + std::to_string(offset) + " the reader stands at " +
                          std::to_string(reader.position()) + ", but the next field is at " + std::to_string(end)};
  }
  return name;
}

void refuse_name(const Bytes& message, std::size_t offset, const std::string& why) {
  const StuckAlarm alarm;
  nk::ByteReader reader{ByteView(message)};
  reader.bytes(offset);
  try {
    const std::string name = nk::detail::read_dns_name(message, reader);
    throw nktest::Failure{"read_dns_name returned a name of " + std::to_string(name.size()) +
                          " characters, but must throw ParseError: " + why};
  } catch (const ParseError&) {
  }
}

void refuse_query(const std::string& name, const std::string& why) {
  try {
    nk::encode_dns_query(1, name, DnsType::A);
  } catch (const ParseError&) {
    return;
  }
  throw nktest::Failure{"encode_dns_query must throw ParseError for a name " + why};
}

void refuse_reply(const Bytes& message, const std::string& why) {
  const StuckAlarm alarm;
  try {
    nk::parse_dns_response(message);
  } catch (const ParseError&) {
    return;
  }
  throw nktest::Failure{"parse_dns_response must throw ParseError: " + why};
}

TEST_CASE("TODO 1: a query, byte for byte") {
  const Bytes expected = ByteWriter().u16(0xABCD).u16(0x0100).u16(1).u16(0).u16(0).u16(0)
      .u8(2).text("pi").u8(7).text("example").u8(0).u16(28).u16(1).take();
  const Bytes actual = nk::encode_dns_query(0xABCD, "pi.example", DnsType::AAAA);
  if (actual != expected) {
    throw nktest::Failure{"the query for pi.example AAAA is\n" + nk::hexdump(actual) + "but must be\n" +
                          nk::hexdump(expected)};
  }
  CHECK(nk::encode_dns_query(0xABCD, "pi.example.", DnsType::AAAA) == expected);   // a dot at the end
}

TEST_CASE("TODO 1: a query like the one behind the genuine answer") {
  const Bytes query = nk::encode_dns_query(0x6056, "www.example.com", DnsType::A);
  CHECK_EQ(query.size(), 33u);
  CHECK(std::equal(query.begin() + 12, query.end(), example_reply.begin() + 12));
}

TEST_CASE("TODO 1: names that cannot be asked for") {
  const std::string l63(63, 'a');
  CHECK_EQ(nk::encode_dns_query(1, l63 + ".x", DnsType::A).size(), 12u + 64 + 2 + 1 + 4);
  refuse_query(l63 + "a.x", "with a label of 64 characters");
  refuse_query("", "that is empty");
  refuse_query(".", "that is only a dot");
  refuse_query("a..b", "with an empty label in the middle (a..b)");
  refuse_query(".a", "with an empty label in front (.a)");
  const std::string l253 = l63 + '.' + l63 + '.' + l63 + '.' + std::string(61, 'b');
  CHECK_EQ(nk::encode_dns_query(1, l253, DnsType::A).size(), 12u + 255 + 4);
  refuse_query(l253 + 'b', "of 254 characters");
}

TEST_CASE("TODO 2: a name without pointers") {
  CHECK_EQ(name_at(example_reply, 12, 29), "www.example.com");
  CHECK_EQ(name_at(miami_reply, 22, 36), "cs.miami.edu");
  CHECK_EQ(name_at(Bytes{0}, 0, 1), ".");
}

TEST_CASE("TODO 2: strange bytes in a name become '?'") {
  const Bytes message = ByteWriter().u8(6).u8(0x1B).text("a. ").u8(0x7F).u8(0xFF).u8(0).take();
  CHECK_EQ(name_at(message, 0, 8), "?a????");
}

TEST_CASE("TODO 2: labels and names that are too long, or cut off") {
  refuse_name(ByteWriter().u8(0x41).text(std::string(65, 'a')).u8(0).take(), 0,
              "0x41 is neither a length up to 63 nor a pointer");
  refuse_name(ByteWriter().u8(0x80).text(std::string(200, 'a')).u8(0).take(), 0,
              "0x80 is neither a length up to 63 nor a pointer");
  // Offset 0 holds a good name. Whoever takes 0x40 or 0x80 for a pointer jumps there and is content.
  refuse_name(ByteWriter().u8(1).text("a").u8(0).u16(0x8000).take(), 3, "a pointer has BOTH top bits set, 0x80 has one");
  refuse_name(ByteWriter().u8(1).text("a").u8(0).u16(0x4000).take(), 3, "a pointer has BOTH top bits set, 0x40 has one");
  refuse_name(ByteWriter().u8(5).text("abc").take(), 0, "the message ends inside a label");
  refuse_name(ByteWriter().u8(3).text("abc").take(), 0, "the message ends without the final 0");

  ByteWriter longest;
  for (int i = 0; i < 3; ++i) longest.u8(63).text(std::string(63, 'a'));
  ByteWriter too_long = longest;
  longest.u8(61).text(std::string(61, 'b')).u8(0);
  too_long.u8(62).text(std::string(62, 'b')).u8(0);
  CHECK_EQ(name_at(longest.view(), 0, 255).size(), 253u);
  refuse_name(too_long.take(), 0, "a name may take 255 bytes, with all length bytes and the final 0; this one has 256");
}

TEST_CASE("TODO 3: pointers in genuine answers") {
  CHECK_EQ(name_at(example_reply, 33, 35), "www.example.com");
  CHECK_EQ(name_at(miami_reply, 56, 58), "cs.miami.edu");         // into the middle of a name
  CHECK_EQ(name_at(miami_reply, 68, 76), "davis.cs.miami.edu");   // a label, then a pointer
  CHECK_EQ(name_at(miami_reply, 90, 92), "davis.cs.miami.edu");   // a pointer to a name with a pointer
}

TEST_CASE("TODO 3: pointers use 14 bits") {
  ByteWriter message;
  message.bytes(Bytes(300, 0)).u8(2).text("pi").u8(0).u16(0xC000 | 300);
  CHECK_EQ(name_at(message.view(), 304, 306), "pi");
}

TEST_CASE("TODO 3: pointers cannot trap the parser") {
  refuse_name(ByteWriter().u16(0xC000).take(), 0, "a pointer to itself");
  refuse_name(ByteWriter().u16(0xC002).u16(0xC000).take(), 0, "two pointers that point at each other");
  refuse_name(ByteWriter().u8(1).text("a").u16(0xC000).take(), 0, "a label, then a pointer back to that label");
  refuse_name(ByteWriter().u16(0xC002).u8(1).text("a").u8(0).take(), 0, "a pointer that points forward");
  refuse_name(ByteWriter().u8(0).u16(0xFFFF).take(), 1, "a pointer to a place outside the message");
  refuse_name(ByteWriter().u8(0).u8(0xC0).take(), 1, "the message ends in the middle of a pointer");
  // The name starts at offset 2. The first jump really goes back, to offset 0. The second goes to 0 again.
  refuse_name(ByteWriter().u8(1).text("a").u8(1).text("b").u16(0xC000).take(), 2,
              "a jump back to offset 0, from where the name runs into the same pointer again");
}

TEST_CASE("TODO 5: id, rcode and flags") {
  const nk::DnsResponse missing = nk::parse_dns_response(reply_start(0, 0x8183).view());
  CHECK_EQ(missing.id, 0x1234);
  CHECK_EQ(missing.rcode, 3u);
  CHECK_EQ(missing.truncated, false);
  CHECK_EQ(missing.answers.size(), 0u);
  CHECK_EQ(nk::parse_dns_response(reply_start(0, 0x8780).view()).truncated, true);
  CHECK_EQ(nk::parse_dns_response(reply_start(0, 0x8580).view()).truncated, false);
  refuse_reply(reply_start(0, 0x0100).take(), "this is a question, not an answer");
}

TEST_CASE("TODO 5: a truncated answer may stop between two records") {
  const nk::DnsResponse response = nk::parse_dns_response(reply_start(4, 0x8380).view());
  CHECK_EQ(response.truncated, true);
  CHECK_EQ(response.answers.size(), 0u);
}

TEST_CASE("TODO 4a, 6: the genuine answer for www.example.com") {
  const nk::DnsResponse response = nk::parse_dns_response(example_reply);
  CHECK_EQ(response.id, 0x6056);
  CHECK_EQ(response.rcode, 0u);
  CHECK_EQ(response.answers.size(), 1u);
  CHECK_EQ(response.answers[0].name, "www.example.com");
  CHECK_EQ(response.answers[0].type, 1);
  CHECK_EQ(response.answers[0].ttl, 21147u);
  CHECK_EQ(response.answers[0].value, "93.184.216.34");
}

TEST_CASE("TODO 6: only answers count, not the records after them") {
  const nk::DnsResponse response = nk::parse_dns_response(miami_reply);
  CHECK_EQ(response.answers.size(), 1u);
  CHECK_EQ(response.answers[0].name, "mcclellan.cs.miami.edu");
  CHECK_EQ(response.answers[0].ttl, 3600u);
  CHECK_EQ(response.answers[0].value, "172.20.0.6");
}

TEST_CASE("TODO 4b, 6: every kind of record in one answer") {
  const nk::DnsResponse response = nk::parse_dns_response(rich_reply());
  CHECK_EQ(response.answers.size(), 5u);
  CHECK_EQ(response.answers[0].type, 5);
  CHECK_EQ(response.answers[0].value, "www.com");
  CHECK_EQ(response.answers[1].value, "192.0.2.7");
  CHECK_EQ(response.answers[1].ttl, 0xFFFFFFFFu);
  CHECK_EQ(response.answers[2].value, "2001:db8::1");
  CHECK_EQ(response.answers[3].value, "abcde");
  CHECK_EQ(response.answers[4].type, 15);
  CHECK_EQ(response.answers[4].value, "(3 bytes)");
}

TEST_CASE("TODO 6: an answer whose name is a pointer loop") {
  // The name of the first record starts at offset 29 = 0x1D and points to itself.
  refuse_reply(reply_start(1).u16(0xC01D).u16(1).u16(1).u32(0).u16(4).u32(0).take(), "the record's name points to itself");
}

TEST_CASE("TODO 4a, 4b, 6: lengths that do not fit") {
  const auto record = [](std::uint16_t type, std::uint16_t length) {
    return reply_start(1).u16(0xC00C).u16(type).u16(1).u32(0).u16(length);
  };
  refuse_reply(record(1, 3).u32(0).take(), "an A record with 3 bytes");
  refuse_reply(record(1, 5).u32(0).u8(0).take(), "an A record with 5 bytes");
  refuse_reply(record(5, 3).u16(0xC00C).u8(0).take(), "a CNAME that uses 2 of its 3 bytes");
  refuse_reply(record(5, 1).u16(0xC00C).take(), "a CNAME that uses 2 bytes but promised 1");
  refuse_reply(record(16, 2).u8(5).u8(0).take(), "a TXT piece that is longer than its record");
  refuse_reply(record(15, 500).u8(0).take(), "a data length beyond the end of the message");
  refuse_reply(reply_start(4).take(), "four answers promised, none there");
}

TEST_CASE("TODO 6: cut or damaged answers only ever cause ParseError") {
  const Bytes good = rich_reply();
  for (std::size_t n = 0; n < good.size(); ++n) {
    refuse_reply(Bytes(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n)),
                 "the message was cut after " + std::to_string(n) + " of " + std::to_string(good.size()) + " bytes");
  }
  std::mt19937 random(42);   // a fixed start value: the same "random" damage in every run
  for (int round = 0; round < 20'000; ++round) {
    Bytes bad = good;
    for (int i = 0; i < 3; ++i) bad[random() % bad.size()] = static_cast<std::uint8_t>(random());
    const StuckAlarm alarm;
    try {
      nk::parse_dns_response(bad);
    } catch (const ParseError&) {
    }
  }
}

TEST_MAIN()
