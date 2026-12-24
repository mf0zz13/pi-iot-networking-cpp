// The conversation: TODO 7 and 8. They need TODO 1 to 5 as well. The broker is played by hand.
#include <thread>

#include "helpers.hpp"

namespace {
// What the client says when it wants to know whether we are alive, and what we answer.
const Bytes kPingreq{0xC0, 0};
const Bytes kPingresp{0xD0, 0};

std::string error_of(nk::MqttClient& client) {   // what poll() throws, "" if nothing
  try {
    client.poll(1s);
  } catch (const std::exception& e) {
    return e.what();
  }
  return "";
}
}  // namespace

TEST_CASE("connect sends CONNECT and accepts the broker's yes") {
  Fake fake(options("t", 60s));
  fake.client->connect(1s);
  same_bytes("the first packet", fake.hear(15),
             {0x10, 13, 0, 4, 'M', 'Q', 'T', 'T', 4, 0x02, 0, 60, 0, 1, 't'});
}

TEST_CASE("connect reports a refusal") {
  Fake fake(options("t"), {0x20, 2, 0, 4});
  std::string error;
  try {
    fake.client->connect(1s);
  } catch (const std::runtime_error& e) {
    error = e.what();
  }
  CHECK_EQ(error, "MQTT: bad user name or password");
}

TEST_CASE("TODO 7a: a QoS 0 message reaches the handler, and gets no answer") {
  Fake fake;
  fake.connect();
  std::vector<MqttMessage> got;
  fake.client->on_message([&](const MqttMessage& m) { got.push_back(m); });
  fake.say({0x31, 5, 0, 1, 't', 'h', 'i'});
  fake.client->poll(1s);
  require(got.size() == 1, "the handler was called " + std::to_string(got.size()) + " times, not once");
  CHECK_EQ(got[0].topic, "t");
  CHECK_EQ(nk::to_text(got[0].payload), "hi");
  CHECK(got[0].retain);
  require(fake.silent(), "a QoS 0 message must not be confirmed");
}

TEST_CASE("TODO 7a: a QoS 1 message is confirmed with its own id") {
  Fake fake;
  fake.connect();
  fake.say({0x32, 5, 0, 1, 't', 0x12, 0x34});   // nobody has set a handler: confirm it anyway
  fake.client->poll(1s);
  same_bytes("the answer", fake.hear(4), {0x40, 2, 0x12, 0x34});
}

TEST_CASE("TODO 7a: the PUBACK comes after the handler, not before") {
  Fake fake;
  fake.connect();
  bool early = false;
  fake.client->on_message([&](const MqttMessage&) { early = !fake.silent(); });
  fake.say({0x32, 5, 0, 1, 't', 0, 5});
  fake.client->poll(1s);
  require(!early, "the PUBACK was already sent while the handler was still working");
  same_bytes("the answer", fake.hear(4), {0x40, 2, 0, 5});
}

TEST_CASE("TODO 7a: no PUBACK if the handler failed") {
  Fake fake;
  fake.connect();
  fake.client->on_message([](const MqttMessage&) { throw std::runtime_error("disk full"); });
  fake.say({0x32, 5, 0, 1, 't', 0, 5});
  CHECK_EQ(error_of(*fake.client), "disk full");
  require(fake.silent(), "a message that was not handled must not be confirmed");
}

TEST_CASE("TODO 7a: a handler may disconnect") {
  Fake fake;
  fake.connect();
  int calls = 0;
  fake.client->on_message([&](const MqttMessage&) {
    ++calls;
    ::shutdown(fake.broker.get(), SHUT_WR);   // this broker hangs up at once
    fake.client->disconnect();
  });
  fake.say({0x32, 5, 0, 1, 't', 0, 5, 0x32, 5, 0, 1, 't', 0, 6});
  CHECK_EQ(error_of(*fake.client), "");
  CHECK_EQ(calls, 1);
  same_bytes("after the handler", fake.hear(6), {0xE0, 0});
}

TEST_CASE("TODO 7b: publish counts unconfirmed messages, PUBACK clears them") {
  Fake fake;
  fake.connect();
  std::vector<std::uint16_t> acked;
  fake.client->on_ack([&](std::uint16_t id) { acked.push_back(id); });
  CHECK_EQ(fake.client->publish({"t", {}}), 0);
  const std::uint16_t first = fake.client->publish({"t", {}, 1});
  const std::uint16_t second = fake.client->publish({"t", {}, 1});
  CHECK_EQ(fake.client->unacked(), 2u);
  fake.say(nk::encode_puback(second));
  fake.client->poll(1s);
  CHECK_EQ(fake.client->unacked(), 1u);
  fake.say(nk::encode_puback(first));
  fake.client->poll(1s);
  CHECK_EQ(fake.client->unacked(), 0u);
  CHECK(acked == (std::vector<std::uint16_t>{second, first}));
}

TEST_CASE("TODO 7b: a second PUBACK for the same id is ignored") {
  Fake fake;
  fake.connect();
  int calls = 0;
  fake.client->on_ack([&](std::uint16_t) { ++calls; });
  const std::uint16_t id = fake.client->publish({"t", {}, 1});
  fake.say(nk::encode_puback(id));
  fake.say(nk::encode_puback(id));
  fake.client->poll(1s);
  fake.client->poll(50ms);
  CHECK_EQ(calls, 1);
}

// In all of these the keep-alive time is 2 seconds, so 1.1 seconds is a little more than half.
TEST_CASE("TODO 8: tick is quiet at first, then sends one ping after half the keep-alive") {
  Fake fake(options("t", 2s));
  fake.connect();
  fake.client->tick();
  require(fake.silent(), "tick() sent something although there was traffic a moment ago");
  std::this_thread::sleep_for(1100ms);
  fake.client->tick();
  same_bytes("after 1.1 seconds of silence", fake.hear(2), kPingreq);
  fake.client->tick();
  require(fake.silent(), "a second ping, although the first one still waits for its answer");
}

TEST_CASE("TODO 8: an answered ping is followed by the next one") {
  Fake fake(options("t", 2s));
  fake.connect();
  for (int round = 0; round < 2; ++round) {
    std::this_thread::sleep_for(1100ms);
    fake.client->tick();
    same_bytes("ping " + std::to_string(round + 1), fake.hear(2), kPingreq);
    fake.say(kPingresp);
    fake.client->process_readable();
  }
}

TEST_CASE("TODO 8: a broker that does not answer is given up") {
  Fake fake(options("t", 2s));
  fake.connect();
  std::this_thread::sleep_for(1100ms);
  fake.client->tick();
  std::this_thread::sleep_for(1100ms);
  CHECK_THROWS(fake.client->tick(), std::runtime_error);
}

TEST_CASE("TODO 8: a client that was busy does not blame the broker") {
  Fake fake(options("t", 2s));
  fake.connect();
  int messages = 0;
  fake.client->on_message([&](const MqttMessage&) { ++messages; });
  std::this_thread::sleep_for(1100ms);
  fake.client->tick();
  // The answer comes at once, behind a long message. But we do not look for a while.
  Bytes long_message{0x30, 0xA3, 0x9C, 0x01, 0, 1, 't'};   // 3 + 20,000 bytes
  long_message.insert(long_message.end(), 20'000, 'x');
  fake.say(long_message);
  fake.say(kPingresp);
  std::this_thread::sleep_for(1100ms);
  try {
    fake.client->tick();
  } catch (const std::runtime_error& e) {
    throw nktest::Failure{std::string("tick() gave up (") + e.what() +
                          ") although the PINGRESP had already arrived. Read what is waiting first."};
  }
  CHECK_EQ(messages, 1);
}

TEST_MAIN()
