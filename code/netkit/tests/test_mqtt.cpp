#include "nk/mqtt.hpp"

#include <sys/socket.h>

#include <memory>
#include <thread>

#include "nk/event_loop.hpp"
#include "nk/tls.hpp"
#include "nktest.hpp"
#include "process.hpp"
using namespace std::chrono_literals;
using nk::Bytes;
using nk::MqttClient;
using nk::MqttDecoder;
using nk::MqttMessage;
using nk::MqttOptions;
using nk::ParseError;
using nk::topic_matches;

namespace {
Bytes bytes(std::string_view text) { return Bytes(text.begin(), text.end()); }
const Bytes kAccepted{0x20, 2, 0, 0};

MqttOptions options(const std::string& id, std::chrono::seconds keep_alive = 30s) {
  MqttOptions o;
  o.client_id = id;
  o.keep_alive = keep_alive;
  return o;
}
std::unique_ptr<MqttClient> client(const nktest::MiniBroker& broker, const MqttOptions& o) {
  auto stream = std::make_unique<nk::TcpStream>(nk::tcp_connect_timeout("127.0.0.1", broker.port(), 2s));
  return std::make_unique<MqttClient>(std::move(stream), o);
}

// A broker that we script by hand, for everything a good broker never does.
struct Fake {
  nk::UniqueFd broker;
  std::unique_ptr<MqttClient> client;
  explicit Fake(const MqttOptions& o = options("t"), const Bytes& first_answer = kAccepted) {
    int fds[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, fds) < 0) nk::throw_errno("socketpair");
    broker.reset(fds[1]);
    nk::set_io_timeout(broker.get(), 1s);
    client = std::make_unique<MqttClient>(std::make_unique<nk::TcpStream>(nk::UniqueFd(fds[0])), o);
    say(first_answer);
  }
  void say(const Bytes& data) { nk::send_all(broker.get(), data); }
  nk::MqttPacket hear() {
    while (true) {
      if (auto packet = decoder.next()) return *packet;
      std::uint8_t buffer[4096];
      const std::size_t n = nk::recv_some(broker.get(), buffer);
      if (n == 0) throw std::runtime_error("client closed");
      decoder.feed(nk::ByteView(buffer, n));
    }
  }
  MqttDecoder decoder;
};
bool decodes_badly(const Bytes& data) {
  MqttDecoder decoder;
  decoder.feed(data);
  try {
    decoder.next();
  } catch (const ParseError&) {
    return true;
  }
  return false;
}
}  // namespace

TEST_CASE("remaining length: the borders between 1, 2, 3 and 4 bytes") {
  using nk::encode_remaining_length;
  CHECK(encode_remaining_length(0) == Bytes{0});
  CHECK(encode_remaining_length(127) == Bytes{0x7F});
  CHECK(encode_remaining_length(128) == (Bytes{0x80, 1}));
  CHECK(encode_remaining_length(16'383) == (Bytes{0xFF, 0x7F}));
  CHECK(encode_remaining_length(16'384) == (Bytes{0x80, 0x80, 1}));
  CHECK(encode_remaining_length(268'435'455) == (Bytes{0xFF, 0xFF, 0xFF, 0x7F}));
  CHECK_THROWS(encode_remaining_length(268'435'456), std::invalid_argument);
}

TEST_CASE("packets, byte by byte") {
  CHECK(nk::encode_connect(options("a", 60s)) ==
        (Bytes{0x10, 13, 0, 4, 'M', 'Q', 'T', 'T', 4, 0x02, 0, 60, 0, 1, 'a'}));
  MqttOptions full = options("a", 1s);
  full.clean_session = false;
  full.username = "u";
  full.password = "p";
  full.will = MqttMessage{"w", bytes("x"), 1, true};
  CHECK(nk::encode_connect(full) ==
        (Bytes{0x10, 25, 0, 4, 'M', 'Q', 'T', 'T', 4, 0xEC, 0, 1, 0, 1, 'a', 0, 1, 'w', 0, 1, 'x', 0, 1, 'u', 0, 1, 'p'}));
  CHECK(nk::encode_publish({"t", bytes("hi")}, 9) == (Bytes{0x30, 5, 0, 1, 't', 'h', 'i'}));
  CHECK(nk::encode_publish({"t", bytes("hi"), 1, true}, 0x102) == (Bytes{0x33, 7, 0, 1, 't', 1, 2, 'h', 'i'}));
  CHECK(nk::encode_subscribe(3, "a/#", 1) == (Bytes{0x82, 8, 0, 3, 0, 3, 'a', '/', '#', 1}));
  CHECK(nk::encode_puback(0x1234) == (Bytes{0x40, 2, 0x12, 0x34}));
  CHECK(nk::encode_pingreq() == (Bytes{0xC0, 0}));
  CHECK(nk::encode_disconnect() == (Bytes{0xE0, 0}));
}

TEST_CASE("we refuse to send what the standard forbids") {
  using std::invalid_argument;
  CHECK_THROWS(nk::encode_publish({"a/+", {}}, 1), invalid_argument);
  CHECK_THROWS(nk::encode_publish({"", {}}, 1), invalid_argument);
  CHECK_THROWS(nk::encode_publish({"a", {}, 1}, 0), invalid_argument);
  CHECK_THROWS(nk::encode_publish({"a", {}, 2}, 1), invalid_argument);
  CHECK_THROWS(nk::encode_publish({std::string(65536, 'a'), {}}, 1), invalid_argument);
  CHECK_THROWS(nk::encode_subscribe(0, "a", 0), invalid_argument);
  CHECK_THROWS(nk::encode_subscribe(1, "a", 2), invalid_argument);
  for (const char* filter : {"", "a+", "+a", "a/#/b", "#a", "a#", "a/b+/c"}) {
    CHECK_THROWS(nk::encode_subscribe(1, filter, 0), invalid_argument);
  }
  MqttOptions o = options("a", 65536s);
  CHECK_THROWS(nk::encode_connect(o), invalid_argument);
  o = options("a");
  o.password = "p";
  CHECK_THROWS(nk::encode_connect(o), invalid_argument);
}

TEST_CASE("the decoder accepts any pieces") {
  Bytes stream = nk::encode_publish({"a/b", Bytes(300, 'x')}, 0);
  for (const Bytes& more : {nk::encode_pingreq(), nk::encode_puback(7)}) {
    stream.insert(stream.end(), more.begin(), more.end());
  }
  for (std::size_t step = 1; step <= stream.size(); ++step) {
    MqttDecoder decoder;
    std::vector<nk::MqttPacket> packets;
    for (std::size_t at = 0; at < stream.size(); at += step) {
      decoder.feed(nk::ByteView(stream).subspan(at, std::min(step, stream.size() - at)));
      while (auto packet = decoder.next()) packets.push_back(*packet);
    }
    CHECK_EQ(packets.size(), 3u);
    CHECK_EQ(nk::parse_publish(packets[0]).first.payload.size(), 300u);
    CHECK_EQ(int{packets[1].type}, 12);
    CHECK(packets[2].body == (Bytes{0, 7}));
  }
}

TEST_CASE("the decoder refuses nonsense early") {
  CHECK(decodes_badly({0x30, 0xFF, 0xFF, 0xFF, 0xFF}));         // a 5th length byte
  CHECK(decodes_badly({0x30, 0xFF, 0xFF, 0xFF, 0x7F}));         // 256 MB
  CHECK(!decodes_badly({0x30, 0x80, 0x80, 0x40}));              // exactly 1 MiB
  CHECK(decodes_badly({0x30, 0x81, 0x80, 0x40}));
  CHECK(decodes_badly({0x00, 0}));
  CHECK(decodes_badly({0xF0, 0}));
  CHECK(decodes_badly({0x21, 2}));                              // CONNACK with flags
  CHECK(!decodes_badly({0x30}));
  CHECK(!decodes_badly({0x30, 0x80}));
}

TEST_CASE("parse_publish") {
  const auto parse = [](std::uint8_t flags, const Bytes& body) { return nk::parse_publish({3, flags, body}); };
  const auto [message, id] = parse(0x0B, {0, 1, 't', 1, 2, 'x'});
  CHECK_EQ(message.topic, "t");
  CHECK_EQ(message.qos, 1);
  CHECK(message.retain);
  CHECK(message.payload == bytes("x"));
  CHECK_EQ(id, 0x102);
  CHECK(parse(0, {0, 1, 't'}).first.payload.empty());
  CHECK_THROWS(parse(2, {0, 1, 't', 0, 0}), ParseError);        // id 0
  CHECK_THROWS(parse(2, {0, 1, 't', 0}), ParseError);
  CHECK_THROWS(parse(4, {0, 1, 't', 0, 1}), ParseError);        // QoS 2
  CHECK_THROWS(parse(6, {0, 1, 't', 0, 1}), ParseError);
  CHECK_THROWS(parse(0, {0, 9, 't'}), ParseError);
  CHECK_THROWS(parse(0, {0, 0}), ParseError);
  CHECK_THROWS(parse(0, {0, 1, '#'}), ParseError);
  CHECK_THROWS(parse(0, {}), ParseError);
}

TEST_CASE("topic filters") {
  CHECK(topic_matches("a/b", "a/b"));
  CHECK(!topic_matches("a/b", "a/B"));
  CHECK(!topic_matches("a/b", "a"));
  CHECK(!topic_matches("a", "a/b"));
  CHECK(topic_matches("a/+/c", "a/b/c"));
  CHECK(topic_matches("a/+", "a/"));
  CHECK(!topic_matches("a/+", "a"));
  CHECK(!topic_matches("a/+", "a/b/c"));
  CHECK(topic_matches("+/+", "/a"));
  CHECK(!topic_matches("+", "/a"));
  CHECK(topic_matches("a/#", "a"));
  CHECK(topic_matches("a/#", "a/b/c"));
  CHECK(!topic_matches("a/#", "ab"));
  CHECK(!topic_matches("a/b/#", "a"));
  CHECK(topic_matches("#", "a/b"));
  CHECK(topic_matches("+/b/#", "a/b/c/d"));
  CHECK(!topic_matches("#", "$SYS/x"));
  CHECK(!topic_matches("+/x", "$SYS/x"));
  CHECK(topic_matches("$SYS/#", "$SYS/x"));
  CHECK(!topic_matches("a/#/c", "a/b/c"));
  CHECK(!topic_matches("a+", "ab"));
  CHECK(!topic_matches("", ""));
}

TEST_CASE("publish and subscribe through a broker, QoS 0 and 1") {
  const nktest::MiniBroker broker;
  const auto sub = client(broker, options("sub")), pub = client(broker, options("pub"));
  std::vector<MqttMessage> got;
  sub->on_message([&](const MqttMessage& m) { got.push_back(m); });
  sub->connect();
  sub->subscribe("home/+/temp", 1);
  std::vector<std::uint16_t> acked;
  pub->on_ack([&](std::uint16_t id) { acked.push_back(id); });
  pub->connect();
  CHECK_EQ(pub->publish({"home/kitchen/temp", bytes("20.5")}), 0);
  const std::uint16_t id = pub->publish({"home/bath/temp", Bytes(20'000, 'x'), 1});
  CHECK(id != 0);
  pub->publish({"home/bath/humidity", bytes("no")});
  CHECK_EQ(pub->unacked(), 1u);
  for (int i = 0; i < 100 && pub->unacked() > 0; ++i) pub->poll(50ms);
  CHECK(acked == std::vector<std::uint16_t>{id});
  for (int i = 0; i < 100 && got.size() < 2; ++i) sub->poll(50ms);
  CHECK_EQ(got.size(), 2u);
  CHECK_EQ(got[0].topic, "home/kitchen/temp");
  CHECK_EQ(got[0].qos, 0);
  CHECK_EQ(got[1].payload.size(), 20'000u);
  CHECK_EQ(got[1].qos, 1);
  sub->disconnect();
  sub->disconnect();
  CHECK_EQ(sub->fd(), -1);
  CHECK_THROWS(sub->publish({"a", {}}), std::runtime_error);
  CHECK_THROWS(sub->poll(0ms), std::runtime_error);
}

TEST_CASE("retained messages arrive on subscribe; the will arrives only after a failure") {
  const nktest::MiniBroker broker;
  MqttOptions with_will = options("device");
  with_will.will = MqttMessage{"state/device", bytes("offline"), 1, true};
  auto device = client(broker, with_will);
  device->connect();
  device->publish({"state/device", bytes("online"), 1, true});
  while (device->unacked() > 0) device->poll(50ms);

  const auto watcher = client(broker, options("watcher"));
  std::vector<std::string> states;
  watcher->on_message([&](const MqttMessage& m) { states.push_back(nk::to_text(m.payload) + (m.retain ? "*" : "")); });
  watcher->connect();
  watcher->subscribe("state/#", 1);
  for (int i = 0; i < 100 && states.empty(); ++i) watcher->poll(50ms);
  device->disconnect();   // a planned goodbye: no will
  watcher->poll(100ms);
  CHECK_EQ(states.size(), 1u);
  CHECK_EQ(states[0], "online*");

  device = client(broker, with_will);
  device->connect();
  device.reset();         // vanishes
  for (int i = 0; i < 100 && states.size() < 2; ++i) watcher->poll(50ms);
  CHECK_EQ(states.back(), "offline");
}

TEST_CASE("works inside an event loop, and handlers may use the client") {
  const nktest::MiniBroker broker;
  const auto device = client(broker, options("device")), user = client(broker, options("user"));
  device->on_message([&](const MqttMessage& m) {
    device->subscribe("extra", 0);
    device->publish({"answer", m.payload, 1});
  });
  std::string answer;
  nk::EventLoop loop;
  user->on_message([&](const MqttMessage& m) { answer = nk::to_text(m.payload); loop.stop(); });
  device->connect();
  user->connect();
  device->subscribe("question", 1);
  user->subscribe("answer", 1);
  loop.add(device->fd(), EPOLLIN, [&](std::uint32_t) { device->process_readable(); });
  loop.add(user->fd(), EPOLLIN, [&](std::uint32_t) { user->process_readable(); });
  user->publish({"question", bytes("42"), 1});
  loop.run();
  CHECK_EQ(answer, "42");
}

TEST_CASE("over TLS with a client certificate, in an event loop") {
  const nktest::TempDir dir;
  nktest::make_test_certs(dir);
  const nktest::MiniBroker broker({"--cert", dir.file("server.pem"), "--key", dir.file("server.key"),
                                   "--ca", dir.file("ca.pem")});
  auto context = nk::TlsContext::client(dir.file("ca.pem"));
  context.use_certificate(dir.file("client.pem"), dir.file("client.key"));
  auto stream = nk::TlsStream::connect(context, nk::tcp_connect("127.0.0.1", broker.port()), "localhost");
  MqttClient mqtt(std::move(stream), options("tls"));
  std::size_t received = 0;
  int count = 0;
  mqtt.on_message([&](const MqttMessage& m) { received += m.payload.size(); ++count; });
  mqtt.connect();
  mqtt.subscribe("t", 1);
  for (int i = 0; i < 20; ++i) mqtt.publish({"t", Bytes(10'000), 1});
  nk::EventLoop loop;
  loop.add(mqtt.fd(), EPOLLIN, [&](std::uint32_t) { mqtt.process_readable(); });
  // If data stayed behind inside OpenSSL, epoll would go silent before everything is here.
  while (count < 20 || mqtt.unacked() > 0) CHECK(loop.run_once(2s));
  CHECK_EQ(received, 200'000u);
  loop.remove(mqtt.fd());
  mqtt.disconnect();
}

TEST_CASE("the broker's refusals have names") {
  for (const auto& [code, word] : std::vector<std::pair<std::uint8_t, std::string>>{
           {1, "version"}, {2, "client id"}, {3, "unavailable"}, {4, "password"}, {5, "authorised"}}) {
    Fake fake(options("x"), {0x20, 2, 0, code});
    std::string error;
    try {
      fake.client->connect();
    } catch (const std::runtime_error& e) {
      error = e.what();
    }
    CHECK(error.find(word) != std::string::npos);
  }
}

TEST_CASE("connect: silence, a closed line and a wrong first packet") {
  Fake silent(options("x"), {});
  const auto start = std::chrono::steady_clock::now();
  CHECK_THROWS(silent.client->connect(100ms), std::runtime_error);
  CHECK(std::chrono::steady_clock::now() - start < 1s);
  Fake closed(options("x"), {});
  closed.broker.reset();
  CHECK_THROWS(closed.client->connect(), std::runtime_error);
  Fake wrong(options("x"), {0xD0, 0});
  CHECK_THROWS(wrong.client->connect(), ParseError);
  Fake twice;
  twice.client->connect();
  CHECK_THROWS(twice.client->connect(), std::logic_error);
}

TEST_CASE("a SUBACK can say no") {
  Fake fake;
  fake.client->connect();
  fake.say({0x90, 3, 0, 1, 0x80});
  std::string error;
  try {
    fake.client->subscribe("secret/#");
  } catch (const std::runtime_error& e) {
    error = e.what();
  }
  CHECK(error.find("secret/#") != std::string::npos);
  fake.say({0x90, 3, 0, 2, 0});
  fake.client->subscribe("open/#");   // the connection itself is still good
  fake.say({0x90, 3, 0, 9, 0});
  CHECK_THROWS(fake.client->poll(1s), ParseError);
}

TEST_CASE("QoS 1 messages are confirmed after the handler, and not if it fails") {
  Fake fake;
  fake.client->connect();
  fake.hear();
  int calls = 0;
  fake.client->on_message([&](const MqttMessage&) { if (++calls == 1) throw std::runtime_error("disk full"); });
  fake.say(nk::encode_publish({"a", {}, 1}, 5));
  CHECK_THROWS(fake.client->poll(1s), std::runtime_error);
  fake.say(nk::encode_publish({"a", {}, 1}, 6));
  fake.client->poll(1s);
  CHECK(fake.hear().body == (Bytes{0, 6}));   // the first answer is for the second message
}

TEST_CASE("packet ids never are 0 and never are reused while unconfirmed") {
  Fake fake;
  fake.client->connect();
  fake.hear();
  const std::uint16_t first = fake.client->publish({"a", {}, 1});
  fake.hear();
  for (int i = 0; i < 70'000; ++i) {
    const std::uint16_t id = fake.client->publish({"a", {}, 1});
    if (id == 0 || id == first) throw nktest::Failure{"bad id " + std::to_string(id)};
    fake.hear();
    fake.say(nk::encode_puback(id));
    fake.client->process_readable();
  }
  CHECK_EQ(fake.client->unacked(), 1u);
}

TEST_CASE("a handler may disconnect in the middle of a batch") {
  Fake fake;
  fake.client->connect();
  int calls = 0;
  fake.client->on_message([&](const MqttMessage&) {
    ++calls;
    fake.broker.reset();
    fake.client->disconnect();
  });
  Bytes two = nk::encode_publish({"a", {}, 1}, 1);
  const Bytes second = nk::encode_publish({"a", {}, 1}, 2);
  two.insert(two.end(), second.begin(), second.end());
  fake.say(two);
  fake.client->poll(1s);
  CHECK_EQ(calls, 1);
  CHECK_EQ(fake.client->fd(), -1);
}

TEST_CASE("process_readable does not wait when there is nothing") {
  Fake fake;
  fake.client->connect();
  const auto start = std::chrono::steady_clock::now();
  fake.client->process_readable();
  CHECK(std::chrono::steady_clock::now() - start < 100ms);
}

TEST_CASE("an idle client pings and stays connected") {
  const nktest::MiniBroker broker;
  const auto idle = client(broker, options("idle", 1s));
  idle->connect();
  const auto end = std::chrono::steady_clock::now() + 2500ms;   // the broker hangs up after 1.5 s
  while (std::chrono::steady_clock::now() < end) idle->poll(5s);
  idle->publish({"a", {}, 1});
  for (int i = 0; i < 50 && idle->unacked() > 0; ++i) idle->poll(50ms);
  CHECK_EQ(idle->unacked(), 0u);
}

TEST_CASE("a frozen broker is noticed within one keep-alive time, even while we publish") {
  nktest::MiniBroker broker;
  const auto device = client(broker, options("device", 1s));
  device->connect();
  broker.signal(SIGSTOP);   // the machine is there, TCP confirms, but nobody answers
  const auto start = std::chrono::steady_clock::now();
  std::string error;
  try {
    while (std::chrono::steady_clock::now() - start < 5s) {
      device->publish({"a", {}});
      device->poll(50ms);
    }
  } catch (const std::runtime_error& e) {
    error = e.what();
  }
  CHECK(error.find("stopped answering") != std::string::npos);
  CHECK(std::chrono::steady_clock::now() - start < 1500ms);
}

TEST_CASE("a client that was busy for too long does not blame the broker") {
  Fake fake(options("busy", 1s));
  fake.client->connect();
  fake.hear();
  std::this_thread::sleep_for(550ms);
  fake.client->tick();
  CHECK_EQ(int{fake.hear().type}, 12);
  // The answer comes at once, behind a lot of other traffic, but we do not look for a while.
  fake.say(nk::encode_publish({"big", Bytes(50'000)}, 0));
  fake.say({0xD0, 0});
  std::this_thread::sleep_for(600ms);
  int messages = 0;
  fake.client->on_message([&](const MqttMessage&) { ++messages; });
  fake.client->tick();
  CHECK_EQ(messages, 1);
  std::this_thread::sleep_for(550ms);
  fake.client->tick();                                          // the next ping
  std::this_thread::sleep_for(550ms);
  CHECK_THROWS(fake.client->tick(), std::runtime_error);        // and nobody answers
}

TEST_CASE("keep_alive 0 means no pings") {
  Fake fake(options("quiet", 0s));
  fake.client->connect();
  fake.hear();
  fake.client->poll(100ms);
  fake.client->tick();
  nk::set_nonblocking(fake.broker.get());
  CHECK_THROWS(fake.hear(), std::system_error);
}

TEST_MAIN()
