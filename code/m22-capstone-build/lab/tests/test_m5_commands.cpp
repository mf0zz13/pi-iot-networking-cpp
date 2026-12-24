// Milestone 5: the device obeys, and a stranger's rubbish does no harm.
#include "rig.hpp"

using namespace rig;

TEST_CASE("the led command switches an LED, until the next change of state") {
  Sentinel::milestone = '5';
  const TempDir dir;
  auto broker = std::make_unique<Broker>();
  const std::uint16_t port = broker->port();
  auto watcher = std::make_unique<Watcher>(*broker);
  Sentinel sentinel(dir, settings(dir, port));
  sentinel.logged("Connecting --Connected--> Online");
  sentinel.shows("green");
  watcher->command(R"({"cmd":"led","led":"red","on":true})");
  sentinel.logged("command: red on");
  sentinel.shows("red green");
  watcher->command(R"({"cmd":"led","led":"green","on":false})");
  sentinel.logged("command: green off");
  sentinel.shows("red");

  watcher.reset();
  broker.reset();
  sentinel.shows("red yellow");
  broker = std::make_unique<Broker>(port);
  sentinel.logged("Connecting --Connected--> Online");
  sentinel.shows("green");                          // and not red: that command is history
}

TEST_CASE("bad commands are refused, change nothing, and do not cost the connection") {
  const TempDir dir;
  const Broker broker;
  Watcher watcher(broker);
  Sentinel sentinel(dir, settings(dir, broker.port()));
  sentinel.logged("Connecting --Connected--> Online");
  sentinel.shows("green");
  for (const char* bad : {"red on", "", R"({"cmd":"led","led":"blue","on":true})", R"({"cmd":"led","led":"red"})",
                          R"({"cmd":"led","led":"red","on":"perhaps"})", R"({"cmd":"reboot"})", R"({"led":"red"})"}) {
    watcher.command(bad);
    sentinel.logged("command refused: ");
  }
  watcher.command(R"({"cmd":"led","led":"yellow","on":true})");
  sentinel.logged("command: yellow on");
  sentinel.shows("yellow green");
  require(sentinel.count("ConnectionLost") == 0, "a bad command must not end the connection");
}

TEST_CASE("a retained command is refused: nobody knows how old it is") {
  const TempDir dir;
  const Broker broker;
  Watcher watcher(broker);
  watcher.command(R"({"cmd":"led","led":"red","on":true})", true);
  watcher.drain();
  Sentinel sentinel(dir, settings(dir, broker.port()));
  sentinel.logged("command refused: ");
  sentinel.shows("green");
}

TEST_CASE("the report command measures now, without waiting for the interval") {
  const TempDir dir;
  const Broker broker;
  Watcher watcher(broker);
  Pairs pairs = settings(dir, broker.port());
  pairs["interval_s"] = "3600";
  Sentinel sentinel(dir, pairs);
  watcher.hear("telemetry", sentinel);              // the one at the start
  sentinel.logged("Connecting --Connected--> Online");
  watcher.command(R"({"cmd":"report"})");
  sentinel.logged("command: report");
  CHECK_EQ(nk::parse_flat_json(nk::to_text(watcher.hear("telemetry", sentinel).payload)).at("value"), "21.209");
}

TEST_MAIN()
