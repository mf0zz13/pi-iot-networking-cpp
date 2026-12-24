// Milestone 3: the connection to the broker, and what happens when it breaks.
#include "rig.hpp"

using namespace rig;

TEST_CASE("one after the other: CONNECT with a will, SUBSCRIBE, and only then \"online\"") {
  Sentinel::milestone = '3';
  const TempDir dir;
  HandBroker broker;
  Pairs pairs = settings(dir, broker.port());
  pairs["interval_s"] = "3600";
  Sentinel sentinel(dir, pairs, {{"MQTT_PASSWORD", "secret"}});
  broker.accept(sentinel);

  const auto connect = broker.expect(nk::mqtt_type::Connect, sentinel);
  nk::MqttOptions wanted;
  wanted.client_id = "bench-7";
  wanted.username = "bench-7";
  wanted.password = "secret";
  wanted.will = nk::MqttMessage{"sentinel/bench-7/status", bytes("offline"), 1, true};
  const nk::Bytes packet = nk::encode_connect(wanted);
  require(connect.body == nk::Bytes(packet.end() - static_cast<std::ptrdiff_t>(connect.body.size()), packet.end()),
          "CONNECT should have: client id and user bench-7, the password from MQTT_PASSWORD, keep-alive 30, "
          "a clean session, and the will \"offline\" on sentinel/bench-7/status with QoS 1, retained. It is:\n" +
              nk::hexdump(connect.body));
  require(!broker.next(300ms), "sentinel must wait for the broker's answer to CONNECT");
  broker.say({0x20, 2, 0, 0});

  const auto subscribe = broker.expect(nk::mqtt_type::Subscribe, sentinel);
  CHECK_EQ(nk::to_text(nk::ByteView(subscribe.body).subspan(4, subscribe.body.size() - 5)), "sentinel/bench-7/command");
  require(!broker.next(300ms), "\"online\" means \"I am listening\", so it must wait for the answer to SUBSCRIBE");
  broker.say({0x90, 3, subscribe.body[0], subscribe.body[1], 1});

  const auto [status, id] = nk::parse_publish(broker.expect(nk::mqtt_type::Publish, sentinel));
  CHECK_EQ(status.topic, "sentinel/bench-7/status");
  CHECK_EQ(nk::to_text(status.payload), "online");
  require(status.qos == 1 && status.retain, "\"online\" needs QoS 1 and the retain flag");
  sentinel.shows("green");   // without a PUBACK: nothing depends on it, so nobody should wait for it
}

TEST_CASE("the status is right for a killed program and for a planned end") {
  const TempDir dir;
  const Broker broker;
  Watcher watcher(broker);
  {
    Sentinel sentinel(dir, settings(dir, broker.port()));
    watcher.hear_status("online", sentinel);
    sentinel.logged("Connecting --Connected--> Online");
    sentinel.signal(SIGKILL);
    watcher.hear_status("offline", sentinel);       // this was the will
  }
  Sentinel sentinel(dir, settings(dir, broker.port()));
  watcher.hear_status("online", sentinel);
  sentinel.stop();
  watcher.hear_status("offline", sentinel);         // and this the program itself
}

TEST_CASE("the broker goes away and comes back: red and yellow, growing delays, green again") {
  const TempDir dir;
  auto broker = std::make_unique<Broker>();
  const std::uint16_t port = broker->port();
  Sentinel sentinel(dir, settings(dir, port));
  sentinel.shows("green");
  broker.reset();
  sentinel.logged("Online --ConnectionLost--> Backoff");
  long longest = 1000;
  for (int i = 0; i < 3; ++i, longest *= 2) {       // module 14: between half the ceiling and the ceiling
    const std::string line = sentinel.logged("next try in ");
    const long delay = std::stol(line.substr(line.find("in ") + 3));
    if (delay < longest / 2 || delay > longest) {
      sentinel.complain("delay number " + std::to_string(i + 1) + " should be " + std::to_string(longest / 2) +
                        " to " + std::to_string(longest) + " ms, and is " + std::to_string(delay));
    }
  }
  sentinel.shows("red yellow");
  broker = std::make_unique<Broker>(port);
  sentinel.logged("Connecting --Connected--> Online");
  sentinel.shows("green");
}

TEST_CASE("a broker that is frozen, but still connected, is noticed too") {
  const TempDir dir;
  const Broker broker;
  Pairs pairs = settings(dir, broker.port());
  pairs["keep_alive_s"] = "2";
  Sentinel sentinel(dir, pairs);
  sentinel.shows("green");
  broker.signal(SIGSTOP);
  sentinel.logged("Online --ConnectionLost--> Backoff");
}

TEST_MAIN()
