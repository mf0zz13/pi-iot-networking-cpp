// Tests for discovery.hpp (TODO 5 to 8). The finder is tested against made-up answers.
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <stop_token>
#include <string>
#include <thread>

#include "discovery.hpp"
#include "nk/tcp_server.hpp"   // local_port
#include "watchdog.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;
using Kind = DiscoveryKind;

static constexpr unsigned time_limit = 25;   // seconds for one test, see watchdog.hpp

// Raw bytes, written by hand, so that these tests do not depend on your encoder.
static const nk::Bytes question_bytes{0x4E, 0x44, 1, 1, 0x00, 0x00, 0x01, 0x02};
static const nk::Bytes answer_bytes{0x4E, 0x44, 1, 2, 0x00, 0x00, 0x01, 0x02,
                                    0x1B, 0x61, 5, 'r', 'o', 'b', 'o', 't'};

static nk::Bytes with(nk::Bytes data, std::size_t position, std::uint8_t value) {
  data.at(position) = value;
  return data;
}

static void refuse(const nk::Bytes& data, const std::string& why) {
  try {
    parse_discovery(data);
  } catch (const nk::ParseError&) {
    return;
  }
  throw nktest::Failure{"parse_discovery must throw ParseError: " + why + "\n" + nk::hexdump(data)};
}

static void expect_bytes(const nk::Bytes& actual, const nk::Bytes& expected) {
  if (actual != expected) {
    throw nktest::Failure{"wrong bytes. Got:\n" + nk::hexdump(actual) + "expected:\n" + nk::hexdump(expected)};
  }
}

TEST_CASE("TODO 5: a question is 8 bytes, an answer carries port and name") {
  expect_bytes(encode_discovery({Kind::Question, 0x102}), question_bytes);
  expect_bytes(encode_discovery({Kind::Answer, 0x102, 7009, "robot"}), answer_bytes);
  expect_bytes(encode_discovery({Kind::Announcement, 0x102, 7009, "robot"}), with(answer_bytes, 3, 3));
}

TEST_CASE("TODO 5: a bad name in our own program is an invalid_argument") {
  CHECK_THROWS(encode_discovery({Kind::Answer, 1, 7009, ""}), std::invalid_argument);
  CHECK_THROWS(encode_discovery({Kind::Announcement, 1, 7009, "two words"}), std::invalid_argument);
  CHECK_THROWS(encode_discovery({Kind::Answer, 1, 7009, std::string(33, 'a')}), std::invalid_argument);
  CHECK_EQ(encode_discovery({Kind::Answer, 1, 7009, std::string(32, 'a')}).size(), std::size_t{43});
}

TEST_CASE("TODO 6: reads the three kinds") {
  const DiscoveryMessage question = parse_discovery(question_bytes);
  CHECK(question.kind == Kind::Question);
  CHECK_EQ(question.id, 0x102u);
  const DiscoveryMessage answer = parse_discovery(answer_bytes);
  CHECK(answer.kind == Kind::Answer);
  CHECK_EQ(answer.id, 0x102u);
  CHECK_EQ(answer.service_port, 7009);
  CHECK_EQ(answer.name, "robot");
  CHECK(parse_discovery(with(answer_bytes, 3, 3)).kind == Kind::Announcement);
}

TEST_CASE("TODO 6: a datagram that ends too early is refused, wherever it ends") {
  for (std::size_t n = 0; n < question_bytes.size(); ++n) {
    refuse({question_bytes.begin(), question_bytes.begin() + static_cast<std::ptrdiff_t>(n)}, "cut short");
  }
  for (std::size_t n = 0; n < answer_bytes.size(); ++n) {
    refuse({answer_bytes.begin(), answer_bytes.begin() + static_cast<std::ptrdiff_t>(n)}, "cut short");
  }
}

TEST_CASE("TODO 6: wrong magic, version or kind, bytes left over, bad names") {
  refuse(with(question_bytes, 0, 'X'), "wrong magic");
  refuse(with(question_bytes, 2, 2), "version 2 does not exist");
  refuse(with(question_bytes, 3, 0), "kind 0 does not exist");
  refuse(with(answer_bytes, 3, 4), "kind 4 does not exist");
  nk::Bytes longer = question_bytes;
  longer.push_back(0);
  refuse(longer, "one byte too many after a question");
  refuse(with(answer_bytes, 10, 4), "the name length says 4, but 5 characters follow");
  refuse(with(answer_bytes, 11, 0x1B), "0x1B (escape) is not allowed in a name");
  refuse({0x4E, 0x44, 1, 2, 0, 0, 0, 1, 0x1B, 0x61, 0}, "an empty name");
  nk::Bytes long_name{0x4E, 0x44, 1, 2, 0, 0, 0, 1, 0x1B, 0x61, 33};
  long_name.resize(long_name.size() + 33, 'a');
  refuse(long_name, "a name of 33 characters");
}

TEST_CASE("TODO 7: a question gets an answer with the same id") {
  const auto answer = answer_to(question_bytes, "robot", 7009);
  if (!answer) throw nktest::Failure{"answer_to returned nullopt for a correct question"};
  expect_bytes(*answer, answer_bytes);
}

TEST_CASE("TODO 7: silence for everything else, and never an exception") {
  CHECK(!answer_to(answer_bytes, "robot", 7009).has_value());              // or two devices talk for ever
  CHECK(!answer_to(with(answer_bytes, 3, 3), "robot", 7009).has_value());   // an announcement
  CHECK(!answer_to(nk::Bytes{}, "robot", 7009).has_value());
  CHECK(!answer_to(nk::as_bytes("GET / HTTP/1.1"), "robot", 7009).has_value());
}

// ---- TODO 8 ------------------------------------------------------------------------------

static nk::SocketAddress address_of(int fd) {
  return nk::resolve("127.0.0.1", nk::local_port(fd), SOCK_DGRAM).front();
}

// `network` receives the questions. Answers can be put into the finder's socket in advance,
// because the kernel keeps datagrams until somebody reads them.
struct Lan {
  nk::UniqueFd network = nk::udp_bind(0);
  nk::UniqueFd finder = nk::udp_bind(0);
  nk::UniqueFd device = nk::udp_bind(0, "127.0.0.2");   // a second address of this machine

  void deliver(nk::ByteView data) { nk::udp_send(device.get(), address_of(finder.get()), data); }
  std::vector<FoundDevice> find(int rounds, std::chrono::milliseconds wait) {
    return find_devices(finder.get(), address_of(network.get()), 0x102, rounds, wait);
  }
};

static void expect_count(const std::vector<FoundDevice>& found, std::size_t expected) {
  if (found.size() == expected) return;
  std::string text = "found " + std::to_string(found.size()) + " devices, expected " + std::to_string(expected);
  for (std::size_t i = 0; i < found.size() && i < 5; ++i) {
    text += "\n          " + found[i].name + " " + found[i].service.to_string();
  }
  throw nktest::Failure{text};
}

TEST_CASE("TODO 8: asks once per round, with the same id every time") {
  Lan lan;
  expect_count(lan.find(3, 20ms), 0);
  for (int round = 1; round <= 3; ++round) {
    const auto question = nk::udp_receive(lan.network.get(), 0ms);
    if (!question) throw nktest::Failure{"question number " + std::to_string(round) + " was not sent"};
    expect_bytes(question->data, question_bytes);
  }
  CHECK(!nk::udp_receive(lan.network.get(), 0ms).has_value());   // no fourth question
}

TEST_CASE("TODO 8: address from the envelope, port and name from the message") {
  Lan lan;
  lan.deliver(answer_bytes);
  const auto found = lan.find(1, 100ms);
  expect_count(found, 1);
  CHECK_EQ(found[0].name, "robot");
  CHECK_EQ(found[0].service.to_string(), "127.0.0.2:7009");

  nk::Bytes no_service = answer_bytes;   // service port 0: listed all the same (rule 6 in lab.md)
  no_service[8] = no_service[9] = 0;
  lan.deliver(no_service);
  const auto without = lan.find(1, 100ms);
  expect_count(without, 1);
  CHECK_EQ(without[0].service.to_string(), "127.0.0.2:0");
}

TEST_CASE("TODO 8: ignores what is not an answer to this question") {
  Lan lan;
  lan.deliver({});
  lan.deliver(nk::as_bytes("rubbish"));
  lan.deliver(question_bytes);                       // right id, but a question
  lan.deliver(with(answer_bytes, 3, 3));             // right id, but an announcement
  lan.deliver(with(answer_bytes, 7, 0x99));          // an answer to somebody else's question
  expect_count(lan.find(1, 100ms), 0);
  lan.deliver(nk::as_bytes("rubbish"));
  lan.deliver(answer_bytes);
  expect_count(lan.find(1, 100ms), 1);               // rubbish must not end the round
}

TEST_CASE("TODO 8: the same service counts once, another port counts as another device") {
  Lan lan;
  lan.deliver(answer_bytes);
  lan.deliver(with(answer_bytes, 9, 0x62));   // port 7010
  lan.deliver(answer_bytes);
  lan.deliver(with(answer_bytes, 11, 'R'));   // the first service again, but now it says "Robot"
  const auto found = lan.find(2, 50ms);
  expect_count(found, 2);
  CHECK_EQ(found[0].name, "robot");           // the first answer counts
}

// How long does this machine need right now for the work that 120 answers make? Nearly all of it is
// comparing each answer with the devices found so far, as known() does. On a quiet Pi 4B that
// is about 30 ms, but on a busy one with a memory checker it takes many seconds. None of your code
// runs here, so a slow find_devices gets no extra time.
static std::chrono::milliseconds time_for_120_answers() {
  const nk::SocketAddress service = nk::resolve("127.0.0.2", 7009, SOCK_DGRAM).front();
  const auto start = Clock::now();
  std::size_t compared = 0;
  for (std::size_t answer = 0; answer < 120; ++answer) {
    for (std::size_t device = 0; device < std::min(answer, max_devices); ++device) {
      if (service.to_string() == service.to_string()) ++compared;
    }
  }
  CHECK_EQ(compared, std::size_t{6950});
  return std::chrono::ceil<std::chrono::milliseconds>(Clock::now() - start);
}

TEST_CASE("TODO 8: at most 100 devices, whatever arrives") {
  // The answers wait in the finder's socket before it starts, so none comes too late. If some are
  // still unread when the round is over, the machine may have become busier in the meantime. So
  // there are two more tries, each with a new measurement.
  for (const int times : {2, 4, 4}) {
    ::alarm(0);   // measuring cannot hang
    const auto needed = time_for_120_answers();
    const auto wait = std::max(200ms, times * needed);
    ::alarm(time_limit + static_cast<unsigned>(wait / 1s));
    Lan lan;
    for (std::uint8_t i = 0; i < 120; ++i) lan.deliver(with(answer_bytes, 9, i));
    const auto start = Clock::now();
    const auto found = lan.find(1, wait);
    const bool used_the_time = Clock::now() - start >= wait;
    if (found.size() >= 100 || !used_the_time || !nk::udp_receive(lan.finder.get(), 0ms)) {
      expect_count(found, 100);
      return;
    }
    std::cout << "        (100 devices: " << found.size() << " found in " << wait.count()
              << " ms, and answers left unread. The comparing alone takes " << needed.count() << " ms here)\n";
  }
  throw nktest::Failure{"120 answers were waiting, but find_devices did not read them all in time. "
                        "What makes it wait or work so long for each answer?"};
}

// For the helper threads below. An exception that leaves a thread ends the whole program, and you
// would see no results at all. A TODO that is not written yet throws one.
template <class Work>
static void in_thread(Work work) {
  try {
    work();
  } catch (const std::exception&) {
    // The test itself fails, too, and says why.
  }
}

// A jthread stops and joins by itself at the end of the test, also when the test fails.
TEST_CASE("TODO 8: two lost questions do no harm") {
  Lan lan;
  const std::jthread device([&lan](std::stop_token stop) {
    in_thread([&] {
      int number = 0;
      while (!stop.stop_requested()) {
        const auto question = nk::udp_receive(lan.network.get(), 20ms);
        if (question && ++number == 3) nk::udp_send(lan.network.get(), question->from, answer_bytes);
      }
    });
  });
  expect_count(lan.find(3, 400ms), 1);
}

TEST_CASE("TODO 8: a flood of datagrams cannot hold the finder") {
  Lan lan;
  const std::jthread flood([&lan](std::stop_token stop) {
    in_thread([&] {
      const auto give_up = Clock::now() + 5s;
      while (!stop.stop_requested() && Clock::now() < give_up) {
        lan.deliver(nk::as_bytes("rubbish"));
        std::this_thread::sleep_for(1ms);
      }
    });
  });
  const auto start = Clock::now();
  lan.find(2, 100ms);
  if (Clock::now() - start > 2s) {
    throw nktest::Failure{"2 rounds of 100 ms took more than 2 s. Use one end time per round, and "
                          "calculate the rest of the time again before every udp_receive"};
  }
}

TEST_CASE("TODO 8: one late datagram does not make the round longer") {
  Lan lan;
  const std::jthread stranger([&lan] {
    std::this_thread::sleep_for(800ms);
    in_thread([&] { lan.deliver(nk::as_bytes("rubbish")); });
  });
  const auto start = Clock::now();
  lan.find(1, 1000ms);
  const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
  if (took > 1500ms) {
    throw nktest::Failure{"a round of 1000 ms took " + std::to_string(took.count()) +
                          " ms, because rubbish arrived after 800 ms. Give udp_receive the time "
                          "that is left, not the full wait"};
  }
}

int main() { return run_with_time_limit(time_limit); }
