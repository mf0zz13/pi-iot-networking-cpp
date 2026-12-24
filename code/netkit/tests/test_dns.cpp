#include "nk/dns.hpp"

#include <random>
#include <thread>

#include "nk/tcp_server.hpp"
#include "nktest.hpp"

using namespace std::chrono_literals;
using nk::Bytes;
using nk::ByteWriter;
using nk::DnsType;

// Header + the question "example.com A". The name starts at offset 12, "com" at offset 20.
static ByteWriter reply_start(std::uint16_t answers, std::uint16_t flags = 0x8180) {
  ByteWriter w;
  w.u16(0x1234).u16(flags).u16(1).u16(answers).u16(0).u16(0);
  w.u8(7).text("example").u8(3).text("com").u8(0).u16(1).u16(1);
  return w;
}

static std::string first_name(nk::ByteView reply) { return nk::parse_dns_response(reply).answers.at(0).name; }

TEST_CASE("the query on the wire") {
  const Bytes expected = ByteWriter().u16(0xABCD).u16(0x0100).u16(1).u16(0).u16(0).u16(0)
      .u8(2).text("pi").u8(7).text("example").u8(0).u16(28).u16(1).take();
  CHECK(nk::encode_dns_query(0xABCD, "pi.example", DnsType::AAAA) == expected);
  CHECK(nk::encode_dns_query(0xABCD, "pi.example.", DnsType::AAAA) == expected);
}

TEST_CASE("names that cannot be encoded") {
  const std::string l63(63, 'a');
  CHECK_EQ(nk::encode_dns_query(1, l63 + ".x", DnsType::A).size(), 12u + 64 + 2 + 1 + 4);
  CHECK_THROWS(nk::encode_dns_query(1, l63 + "a.x", DnsType::A), nk::ParseError);
  CHECK_THROWS(nk::encode_dns_query(1, "", DnsType::A), nk::ParseError);
  CHECK_THROWS(nk::encode_dns_query(1, "a..b", DnsType::A), nk::ParseError);
  CHECK_THROWS(nk::encode_dns_query(1, ".a", DnsType::A), nk::ParseError);
  const std::string l253 = l63 + '.' + l63 + '.' + l63 + '.' + std::string(61, 'b');
  CHECK_EQ(nk::encode_dns_query(1, l253, DnsType::A).size(), 12u + 255 + 4);
  CHECK_THROWS(nk::encode_dns_query(1, l253 + 'b', DnsType::A), nk::ParseError);
}

static Bytes rich_reply() {
  ByteWriter w = reply_start(5);
  w.u16(0xC00C).u16(5).u16(1).u32(300).u16(6).u8(3).text("www").u16(0xC014);              // CNAME www.com
  w.u16(0xC00C).u16(1).u16(1).u32(0xFFFFFFFF).u16(4).u8(93).u8(184).u8(216).u8(34);        // A
  w.u16(0xC00C).u16(28).u16(1).u32(60).u16(16).u32(0x20010DB8).u32(0).u32(0).u32(1);       // AAAA
  w.u16(0xC00C).u16(16).u16(1).u32(5).u16(7).u8(3).text("abc").u8(2).text("de");           // TXT, two pieces
  w.u16(0xC00C).u16(15).u16(1).u32(5).u16(3).u8(0).u8(1).u8(0);                            // MX
  return w.take();
}

TEST_CASE("a reply with all record types and compressed names") {
  const nk::DnsResponse r = nk::parse_dns_response(rich_reply());
  CHECK_EQ(r.id, 0x1234);
  CHECK_EQ(r.rcode, 0u);
  CHECK(!r.truncated);
  CHECK_EQ(r.answers.size(), 5u);
  CHECK_EQ(r.answers[0].name, "example.com");
  CHECK_EQ(r.answers[0].value, "www.com");
  CHECK_EQ(r.answers[0].ttl, 300u);
  CHECK_EQ(r.answers[1].value, "93.184.216.34");
  CHECK_EQ(r.answers[1].ttl, 0xFFFFFFFFu);
  CHECK_EQ(r.answers[2].value, "2001:db8::1");
  CHECK_EQ(r.answers[3].value, "abcde");
  CHECK_EQ(r.answers[4].type, 15);
  CHECK_EQ(r.answers[4].value, "(3 bytes)");
}

TEST_CASE("rcode and truncation flags") {
  CHECK(nk::parse_dns_response(reply_start(0, 0x8183).view()).rcode == 3);
  CHECK(nk::parse_dns_response(reply_start(4, 0x8380).view()).truncated);
  CHECK_THROWS(nk::parse_dns_response(reply_start(4).view()), nk::ParseError);   // four promised, none there
  CHECK_THROWS(nk::parse_dns_response(nk::encode_dns_query(1, "a", DnsType::A)), nk::ParseError);
}

TEST_CASE("compression pointers cannot trap the parser") {
  const auto with_name = [](std::initializer_list<std::uint16_t> words) {
    ByteWriter w = reply_start(1);   // 29 bytes, so the record's name starts at offset 29 = 0x1D
    for (const std::uint16_t word : words) w.u16(word);
    w.u16(1).u16(1).u32(0).u16(4).u32(0);
    return w.take();
  };
  CHECK_EQ(first_name(with_name({0xC00C})), "example.com");
  CHECK_THROWS(nk::parse_dns_response(with_name({0xC01D})), nk::ParseError);           // to itself
  CHECK_THROWS(nk::parse_dns_response(with_name({0x0161, 0xC01D})), nk::ParseError);   // 'a', then back: a loop
  CHECK_THROWS(nk::parse_dns_response(with_name({0xC01F, 0xC01D})), nk::ParseError);   // forward
  CHECK_THROWS(nk::parse_dns_response(with_name({0xFFFF})), nk::ParseError);           // outside
  CHECK_THROWS(nk::parse_dns_response(with_name({0x4161})), nk::ParseError);           // reserved label type
}

TEST_CASE("names with strange bytes are made harmless") {
  ByteWriter w;
  w.u16(1).u16(0x8180).u16(0).u16(1).u16(0).u16(0);
  w.u8(4).u8(0x1B).text("a.").u8(0xFF).u8(0).u16(1).u16(1).u32(0).u16(4).u32(0);
  CHECK_EQ(first_name(w.view()), "?a??");
}

TEST_CASE("record lengths must fit") {
  CHECK_THROWS(nk::parse_dns_response(reply_start(1).u16(0xC00C).u16(1).u16(1).u32(0).u16(3).u32(0).view()), nk::ParseError);
  CHECK_THROWS(nk::parse_dns_response(reply_start(1).u16(0xC00C).u16(5).u16(1).u32(0).u16(3).u16(0xC00C).u8(0).view()), nk::ParseError);
  CHECK_THROWS(nk::parse_dns_response(reply_start(1).u16(0xC00C).u16(16).u16(1).u32(0).u16(2).u8(5).u8(0).view()), nk::ParseError);
}

TEST_CASE("cut or damaged replies only ever cause ParseError") {
  const Bytes good = rich_reply();
  for (std::size_t n = 0; n < good.size(); ++n) {
    CHECK_THROWS(nk::parse_dns_response(nk::ByteView(good).first(n)), nk::ParseError);
  }
  std::mt19937 random(42);
  for (int round = 0; round < 20'000; ++round) {
    Bytes bad = good;
    for (int i = 0; i < 3; ++i) bad[random() % bad.size()] = static_cast<std::uint8_t>(random());
    try {
      nk::parse_dns_response(bad);
    } catch (const nk::ParseError&) {
    }
  }
}

TEST_CASE("lookup ignores false answers and accepts the right one") {
  const nk::UniqueFd server = nk::udp_bind(0);
  const nk::UniqueFd stranger = nk::udp_bind(0);
  std::thread responder([&] {
    const auto query = nk::udp_receive(server.get(), 5s);
    if (!query) return;
    Bytes reply = query->data;
    reply[2] = 0x81;
    reply[7] = 1;
    reply[13] = 'P';   // the server changes the case of "pi"
    const Bytes record = ByteWriter().u16(0xC00C).u16(1).u16(1).u32(9).u16(4).u32(0x0A000001).take();
    reply.insert(reply.end(), record.begin(), record.end());

    Bytes wrong_id = reply;
    wrong_id[0] ^= 0xFF;
    Bytes wrong_name = reply;
    wrong_name[14] = 'x';
    nk::udp_send(stranger.get(), query->from, reply);
    nk::udp_send(server.get(), query->from, nk::as_bytes("junk"));
    nk::udp_send(server.get(), query->from, nk::as_bytes(""));
    nk::udp_send(server.get(), query->from, wrong_id);
    nk::udp_send(server.get(), query->from, wrong_name);
    reply.back() = 2;
    nk::udp_send(server.get(), query->from, reply);
  });
  std::optional<nk::DnsResponse> response;
  try {
    response = nk::dns_lookup("127.0.0.1", "pi.example", DnsType::A, 5s, nk::local_port(server.get()));
  } catch (const std::exception& e) {
    std::cout << e.what() << "\n";
  }
  responder.join();
  CHECK(response.has_value());
  CHECK_EQ(response->answers.at(0).value, "10.0.0.2");
  CHECK_EQ(response->answers.at(0).name, "Pi.example");
}

TEST_CASE("a silent server gives nullopt") {
  const nk::UniqueFd server = nk::udp_bind(0);
  CHECK(!nk::dns_lookup("127.0.0.1", "a", DnsType::A, 50ms, nk::local_port(server.get())));
}

TEST_MAIN()
