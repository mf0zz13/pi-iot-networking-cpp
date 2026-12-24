// The whole thing: field_node on your three headers, with a broker that goes away and comes back.
#include <algorithm>
#include <chrono>
#include <csignal>
#include <thread>

#include "helpers.hpp"

#include "nk/mqtt.hpp"
#include "nk/stream.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;

namespace {

void write_settings(const std::string& path, const std::string& port, const std::string& spool) {
  write_file(path, "device_id = bench-7\nbroker = 127.0.0.1\nport = " + port +
                       "   # chosen by the test\ninterval_s = 1\nsave_every_s = 1\nspool_file = " + spool + "\n");
}

nktest::Process start_node(const std::string& settings) {
  return nktest::Process({std::string(LAB_BIN_DIR) + "/lab_field_node", settings});
}

// Skips lines until one contains the text.
std::string printed(nktest::Process& node, const std::string& text) {
  std::string all;
  for (int i = 0; i < 60; ++i) {
    const std::string line = node.read_line();
    if (line.find(text) != std::string::npos) return line;
    if (line.empty()) break;   // it has ended, or was silent for 10 seconds
    all += "\n          " + line;
  }
  throw nktest::Failure{"field_node never printed \"" + text + "\". It printed:" + (all.empty() ? " nothing" : all)};
}

}  // namespace

TEST_CASE("a mistake in the settings leads to Fault, and the program still stops politely") {
  const nktest::TempDir dir;
  write_settings(dir.file("conf"), "88e3", dir.file("spool"));
  nktest::Process node = start_node(dir.file("conf"));
  printed(node, "config: 'port' should be a whole number, not '88e3'");
  printed(node, "Booting --BootFailed--> Fault");
  node.signal(SIGTERM);
  CHECK_EQ(node.wait(), 0);
}

TEST_CASE("readings survive an outage AND a kill, and arrive in order without a gap") {
  const nktest::TempDir dir;
  // A port where nobody listens: we take one, and close it again.
  const std::uint16_t nobody = nk::local_port(nk::tcp_listen(0).get());
  write_settings(dir.file("conf"), std::to_string(nobody), dir.file("spool"));
  {
    nktest::Process node = start_node(dir.file("conf"));
    printed(node, "Connecting --ConnectFailed--> Backoff");
    printed(node, "waiting on the card: 3");
  }   // SIGKILL
  const nktest::MiniBroker broker;
  nk::MqttOptions options;
  options.client_id = "watcher";
  nk::MqttClient watcher(std::make_unique<nk::TcpStream>(nk::tcp_connect("127.0.0.1", broker.port())), options);
  std::vector<std::string> heard;
  watcher.on_message([&](const nk::MqttMessage& message) { heard.push_back(nk::to_text(message.payload)); });
  watcher.connect(2s);
  watcher.subscribe("sentinel/bench-7/telemetry", 1);

  write_settings(dir.file("conf"), std::to_string(broker.port()), dir.file("spool"));
  nktest::Process node = start_node(dir.file("conf"));
  printed(node, "bench-7: 3 readings from last time");
  const auto deadline = std::chrono::steady_clock::now() + 10s;
  while (heard.size() < 5 && std::chrono::steady_clock::now() < deadline) watcher.poll(50ms);
  require(heard.size() >= 5, "only " + std::to_string(heard.size()) + " readings arrived within 10 seconds");
  // The simulated sensor starts every run with 21, 21.209, 21.416.
  const std::vector<std::string> values{"21", "21.209", "21.416", "21", "21.209"};
  for (std::size_t i = 0; i < values.size(); ++i) {
    require(heard[i].find("\"value\":" + values[i] + ",") != std::string::npos,
            "reading " + std::to_string(i + 1) + " should have the value " + values[i] + ": " + heard[i]);
  }
  node.signal(SIGTERM);
  CHECK_EQ(node.wait(), 0);
}

TEST_MAIN()
