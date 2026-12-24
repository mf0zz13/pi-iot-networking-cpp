// Milestone 4: readings travel, and an outage costs none of them.
#include "rig.hpp"

using namespace rig;

TEST_CASE("a reading arrives in the format of the topic table") {
  Sentinel::milestone = '4';
  const TempDir dir;
  const Broker broker;
  Watcher watcher(broker);
  Sentinel sentinel(dir, settings(dir, broker.port()));
  const nk::MqttMessage message = watcher.hear("telemetry", sentinel);
  const auto fields = nk::parse_flat_json(nk::to_text(message.payload));
  CHECK_EQ(fields.at("metric"), "temperature");
  CHECK_EQ(fields.at("value"), "21");
  CHECK_EQ(fields.at("unit"), "C");
  const auto age = nk::unix_ms_now() - std::stoll(fields.at("time_ms"));
  require(age >= 0 && age < 60'000, "time_ms should be the time of the measurement in milliseconds since 1970");
}

TEST_CASE("one at a time; without an acknowledgement the reading stays, and is sent again") {
  const TempDir dir;
  HandBroker broker;
  Sentinel sentinel(dir, settings(dir, broker.port()));
  broker.welcome(sentinel);
  const auto first = nk::parse_publish(broker.expect(nk::mqtt_type::Publish, sentinel)).first;
  require(!broker.next(1500ms), "a second reading was sent before the first one was acknowledged");
  broker.hang_up();                                 // did it arrive? The device cannot know.

  broker.welcome(sentinel);
  const auto [again, id] = nk::parse_publish(broker.expect(nk::mqtt_type::Publish, sentinel));
  CHECK_EQ(nk::to_text(again.payload), nk::to_text(first.payload));
  broker.say(nk::encode_puback(id));
  const auto second = nk::parse_publish(broker.expect(nk::mqtt_type::Publish, sentinel)).first;
  require(second.payload != first.payload, "an acknowledged reading was sent once more");
}

TEST_CASE("the connection breaks while the device is busy with an acknowledgement") {
  const TempDir dir;
  HandBroker broker;
  Sentinel sentinel(dir, settings(dir, broker.port()));
  broker.welcome(sentinel);
  const auto id = nk::parse_publish(broker.expect(nk::mqtt_type::Publish, sentinel)).second;
  ::poll(nullptr, 0, 2500);                         // meanwhile the next readings queue up
  sentinel.signal(SIGSTOP);
  broker.say(nk::encode_puback(id));
  broker.slam_the_door();
  sentinel.signal(SIGCONT);                         // reads the PUBACK, sends the next one, and fails
  sentinel.logged("Online --ConnectionLost--> Backoff");
  broker.welcome(sentinel);                         // still alive, and it goes on with the next reading
  const auto next = nk::parse_publish(broker.expect(nk::mqtt_type::Publish, sentinel)).first;
  CHECK_EQ(nk::parse_flat_json(nk::to_text(next.payload)).at("value"), "21.209");
}

TEST_CASE("an outage loses nothing") {
  const TempDir dir;
  auto broker = std::make_unique<Broker>();
  const std::uint16_t port = broker->port();
  auto watcher = std::make_unique<Watcher>(*broker);
  auto sentinel = std::make_unique<Sentinel>(dir, settings(dir, port));
  Curve curve;
  for (int i = 0; i < 2; ++i) watcher->hear("telemetry", *sentinel);

  // Freeze the device while we change things. So we see every message, and the result does not
  // depend on who is faster.
  sentinel->signal(SIGSTOP);
  watcher->drain();
  for (const std::string& reading : watcher->readings()) curve.follow(reading);
  broker.reset();
  watcher.reset();
  sentinel->signal(SIGCONT);
  sentinel->logged("Online --ConnectionLost--> Backoff");
  sentinel->on_card(3);

  sentinel->signal(SIGSTOP);
  broker = std::make_unique<Broker>(port);
  watcher = std::make_unique<Watcher>(*broker);
  sentinel->signal(SIGCONT);
  for (int i = 0; i < 5; ++i) watcher->hear("telemetry", *sentinel);
  sentinel->signal(SIGSTOP);
  watcher->drain();
  const std::vector<std::string> after = watcher->readings();
  for (const std::string& reading : after) curve.follow(reading);
  require(curve.count() >= 6, "only " + std::to_string(curve.count()) + " different readings arrived");
}

TEST_CASE("readings from before a kill arrive first, then the new ones") {
  const TempDir dir;
  const std::uint16_t port = unused_port();
  {
    Sentinel sentinel(dir, settings(dir, port));
    sentinel.on_card(3);
  }                                                 // SIGKILL
  const Broker broker(port);
  Watcher watcher(broker);
  Sentinel sentinel(dir, settings(dir, port));
  const std::string line = sentinel.logged("readings from last time");
  const int old = std::stoi(line.substr(line.find("dev, ") + 5));
  Curve curve;
  for (int i = 0; i < old; ++i) curve.follow(nk::to_text(watcher.hear("telemetry", sentinel).payload));
  curve.restart();
  for (int i = 0; i < 2; ++i) curve.follow(nk::to_text(watcher.hear("telemetry", sentinel).payload));
}

TEST_MAIN()
