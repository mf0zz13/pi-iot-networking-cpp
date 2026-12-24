// TODO 7 and 8: asking a server over UDP. The server is a fake one on this machine.
#include <chrono>
#include <string>

#include "fake_dns.hpp"
#include "nk/dns.hpp"
#include "nktest.hpp"
#include "packets.hpp"
#include "stuck_alarm.hpp"

using namespace std::chrono_literals;
using nk::Bytes;
using nk::DnsType;

Bytes changed(Bytes message, std::size_t offset, std::uint8_t value) {
  message.at(offset) = value;
  return message;
}

std::string first_value(const std::optional<nk::DnsResponse>& response) {
  if (!response) throw nktest::Failure{"dns_lookup returned nullopt, but the right answer did arrive"};
  if (response->answers.empty()) throw nktest::Failure{"dns_lookup returned a response without answers"};
  return response->answers[0].value;
}

TEST_CASE("TODO 7: which replies belong to our question") {
  const Bytes query(example_reply.begin(), example_reply.begin() + 33);   // same id, same question
  CHECK_EQ(nk::detail::answers_dns_query(query, example_reply), true);
  CHECK_EQ(nk::detail::answers_dns_query(query, query), true);            // the shortest that can match
  CHECK_EQ(nk::detail::answers_dns_query(query, changed(example_reply, 0, 0x61)), false);    // id, first byte
  CHECK_EQ(nk::detail::answers_dns_query(query, changed(example_reply, 1, 0x57)), false);    // id, second byte
  CHECK_EQ(nk::detail::answers_dns_query(query, changed(example_reply, 13, 'v')), false);    // vww.example.com
  CHECK_EQ(nk::detail::answers_dns_query(query, changed(example_reply, 30, 28)), false);     // type AAAA
}

TEST_CASE("TODO 7: upper and lower case are the same name") {
  const Bytes query(example_reply.begin(), example_reply.begin() + 33);
  CHECK_EQ(nk::detail::answers_dns_query(query, changed(example_reply, 13, 'W')), true);
  CHECK_EQ(nk::detail::answers_dns_query(changed(query, 17, 'E'), example_reply), true);
  // '-' (0x2D) and 0x0D differ only in the bit that separates 'A' from 'a'. They are not letters.
  CHECK_EQ(nk::detail::answers_dns_query(changed(query, 14, '-'), changed(example_reply, 14, 0x0D)), false);
}

TEST_CASE("TODO 7: a reply that is too short") {
  const Bytes query(example_reply.begin(), example_reply.begin() + 33);
  CHECK_EQ(nk::detail::answers_dns_query(query, Bytes{}), false);
  CHECK_EQ(nk::detail::answers_dns_query(query, Bytes{0x60, 0x56}), false);
  CHECK_EQ(nk::detail::answers_dns_query(query, nk::ByteView(example_reply).first(32)), false);
}

TEST_CASE("TODO 8: a simple lookup") {
  const FakeDns dns([](int server, int, const nk::Datagram& question) {
    nk::udp_send(server, question.from, answer_for(question.data, 0x0A000001));
  });
  CHECK_EQ(first_value(nk::dns_lookup("127.0.0.1", "pi.example", DnsType::A, 5s, dns.port())), "10.0.0.1");
}

TEST_CASE("TODO 8: false answers are skipped, the right one is taken") {
  const FakeDns dns([](int server, int stranger, const nk::Datagram& question) {
    const Bytes evil = answer_for(question.data, 0x06060606);
    nk::udp_send(stranger, question.from, evil);                                          // wrong sender
    nk::udp_send(server, question.from, nk::as_bytes("junk"));
    nk::udp_send(server, question.from, nk::as_bytes(""));
    nk::udp_send(server, question.from, changed(evil, 0, evil[0] ^ 0xFF));                // wrong id
    nk::udp_send(server, question.from, changed(evil, 14, 'x'));                          // wrong name
    nk::udp_send(server, question.from, changed(answer_for(question.data, 0x0A000002), 13, 'P'));
  });
  const auto response = nk::dns_lookup("127.0.0.1", "pi.example", DnsType::A, 5s, dns.port());
  CHECK_EQ(first_value(response), "10.0.0.2");   // 6.6.6.6 means that a false answer was believed
  CHECK_EQ(response->answers[0].name, "Pi.example");
}

TEST_CASE("TODO 8: a silent server gives nullopt") {
  const FakeDns dns([](int, int, const nk::Datagram&) {});
  CHECK(!nk::dns_lookup("127.0.0.1", "pi.example", DnsType::A, 100ms, dns.port()));
}

TEST_CASE("TODO 8: junk does not make the wait longer") {
  const FakeDns dns([](int server, int, const nk::Datagram& question) {
    for (int i = 0; i < 60; ++i) {   // three seconds of noise
      nk::udp_send(server, question.from, nk::as_bytes("junk"));
      ::usleep(50'000);
    }
  });
  const auto start = std::chrono::steady_clock::now();
  CHECK(!nk::dns_lookup("127.0.0.1", "pi.example", DnsType::A, 300ms, dns.port()));
  const auto waited = std::chrono::steady_clock::now() - start;
  if (waited > 2s) {
    throw nktest::Failure{"asked to wait 300 ms at most, but it took more than 2 s while junk kept arriving"};
  }

  // One piece of junk shortly before the end, then silence. A new full wait would now begin.
  const FakeDns late([](int server, int, const nk::Datagram& question) {
    ::usleep(700'000);
    nk::udp_send(server, question.from, nk::as_bytes("junk"));
  });
  const auto again = std::chrono::steady_clock::now();
  CHECK(!nk::dns_lookup("127.0.0.1", "pi.example", DnsType::A, 1s, late.port()));
  if (std::chrono::steady_clock::now() - again > 1400ms) {
    throw nktest::Failure{"asked to wait 1 s at most, but junk after 0.7 s started a new full wait. "
                          "Give udp_receive only the time that is left"};
  }
}

TEST_CASE("TODO 8: a damaged answer to our question is a ParseError") {
  const FakeDns dns([](int server, int, const nk::Datagram& question) {
    Bytes reply = answer_for(question.data, 0x0A000001);
    const std::size_t record = question.data.size();   // the record starts where the question ended
    reply[record + 1] = static_cast<std::uint8_t>(record);   // its name points to itself
    nk::udp_send(server, question.from, reply);
  });
  const StuckAlarm alarm;   // without the check of TODO 3, the parser would never return
  CHECK_THROWS(nk::dns_lookup("127.0.0.1", "pi.example", DnsType::A, 2s, dns.port()), nk::ParseError);
}

TEST_MAIN()
