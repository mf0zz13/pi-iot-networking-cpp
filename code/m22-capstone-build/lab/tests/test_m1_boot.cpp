// Milestone 1, from the tutorial: settings, states, lamps, and a clean end.
#include "rig.hpp"
#include "settings.hpp"

using namespace rig;

namespace {

const std::string kSmallest = "device_id = bench-7\nbroker = sentinel.local\nspool_file = /tmp/spool\n";

Settings read(const std::string& more) { return read_settings(nk::Config::parse(kSmallest + more)); }

void refused(const std::string& more, const std::string& why) {
  try {
    read(more);
  } catch (const nk::ParseError&) {
    return;
  }
  throw nktest::Failure{"read_settings() accepted \"" + more + "\". " + why};
}

}  // namespace

TEST_CASE("settings: safe and useful values when the file says nothing") {
  ::unsetenv("MQTT_PASSWORD");
  const Settings s = read("");
  CHECK_EQ(s.device_id, "bench-7");
  CHECK_EQ(s.broker, "sentinel.local");
  CHECK_EQ(s.port, 8883);
  CHECK_EQ(s.tls, true);
  CHECK_EQ(s.ca_file, "");
  CHECK_EQ(s.user, "bench-7");
  CHECK_EQ(s.password, "");
  CHECK_EQ(s.keep_alive.count(), 30);
  CHECK_EQ(s.interval.count(), 10);
  CHECK_EQ(s.save_every.count(), 60);
  CHECK_EQ(s.spool_max, std::size_t{8640});
  CHECK_EQ(s.http_address, "127.0.0.1");
  CHECK_EQ(s.http_port, 8080);
  CHECK_EQ(s.discovery_port, 7011);
}

TEST_CASE("settings: what cannot be right is refused at the start") {
  refused("port = 70000\n", "Ports end at 65535.");
  refused("port = 0\n", "A broker cannot live on port 0.");
  refused("interval_s = 0\n", "A timer with the interval 0 never fires.");
  refused("spool_max = 0\n", "A spool needs room for one record at least.");
  refused("tls = maybe\n", "Only true or false.");
  bool caught = false;
  try {
    read_settings(nk::Config::parse("device_id = Bench/7\nbroker = b\nspool_file = s\n"));
  } catch (const nk::ParseError&) {
    caught = true;
  }
  require(caught, "the device id \"Bench/7\" would lead to somebody else's topics, and must be a ParseError");
}

TEST_CASE("settings: no TLS only towards this very machine") {
  refused("tls = false\n", "The broker sentinel.local is somewhere in the network, so TLS is not optional.");
  const Settings s = read_settings(nk::Config::parse(
      "device_id = bench-7\nbroker = localhost\nspool_file = s\ntls = false\nport = 1883\n"));
  CHECK_EQ(s.tls, false);
}

TEST_CASE("a mistake in the settings: red LED, a reason in the log, and still a clean end") {
  Sentinel::milestone = '1';
  const TempDir dir;
  Pairs pairs = settings(dir, 1883);
  pairs["port"] = "88e3";
  Sentinel sentinel(dir, pairs);
  sentinel.logged("config: 'port' should be a whole number");
  sentinel.logged("Booting --BootFailed--> Fault");
  sentinel.shows("red");
  sentinel.stop();
  sentinel.shows("");
}

TEST_CASE("good settings: lamp test, then the first attempt to connect") {
  const TempDir dir;
  Sentinel sentinel(dir, settings(dir, unused_port()));
  sentinel.shows("red yellow green");
  sentinel.logged("Booting --BootOk--> Connecting");
  sentinel.stop();
  sentinel.shows("");
  require(sentinel.count("goodbye") == 1, "the program should end by returning from main()");
}

TEST_MAIN()
