// The whole thing: your MqttClient inside mqtt_device, talking to the course's test broker.
#include <filesystem>

#include "helpers.hpp"

#include "nk/connect.hpp"
#include "nk/tls.hpp"

namespace {

nktest::Process start_device(const nktest::MiniBroker& broker, const std::string& ca_file = "") {
  std::vector<std::string> command{std::string(LAB_BIN_DIR) + "/lab_mqtt_device", "localhost",
                                   std::to_string(broker.port()), "bench-7"};
  if (!ca_file.empty()) command.push_back(ca_file);
  return nktest::Process(command);
}

// A second client that writes down everything it hears, as "topic payload", with a * if retained.
class Watcher {
 public:
  explicit Watcher(std::unique_ptr<nk::Stream> stream)
      : client_(std::move(stream), options("watcher")) {
    client_.on_message([this](const MqttMessage& m) {
      heard_.push_back(m.topic + " " + nk::to_text(m.payload) + (m.retain ? "*" : ""));
    });
    client_.connect(2s);
    client_.subscribe("sentinel/#", 1);
  }
  explicit Watcher(const nktest::MiniBroker& broker)
      : Watcher(std::make_unique<nk::TcpStream>(nk::tcp_connect("127.0.0.1", broker.port()))) {}

  // Waits until a line that starts like this has arrived, and returns it.
  std::string wait_for(const std::string& start) {
    const auto deadline = std::chrono::steady_clock::now() + 5s;
    while (std::chrono::steady_clock::now() < deadline) {
      for (; next_ < heard_.size(); ++next_) {
        if (heard_[next_].starts_with(start)) return heard_[next_++];
      }
      client_.poll(50ms);
    }
    std::string all;
    for (const auto& line : heard_) all += "\n          " + line;
    throw nktest::Failure{"nothing like \"" + start + "\" arrived within 5 seconds. Heard:" + all};
  }
  nk::MqttClient& client() { return client_; }

 private:
  std::vector<std::string> heard_;
  std::size_t next_ = 0;
  nk::MqttClient client_;
};

// Skips lines until one starts like this. The device prints one at least every 5 seconds.
std::string printed(nktest::Process& device, const std::string& start) {
  for (int i = 0; i < 20; ++i) {
    const std::string line = device.read_line();
    if (line.starts_with(start)) return line;
  }
  throw nktest::Failure{"mqtt_device never printed \"" + start + "\""};
}

}  // namespace

TEST_CASE("the device comes online, reports, obeys, and says goodbye") {
  const nktest::MiniBroker broker;
  Watcher watcher(broker);
  nktest::Process device = start_device(broker);
  watcher.wait_for("sentinel/bench-7/status online");
  const std::string report = watcher.wait_for("sentinel/bench-7/telemetry ");
  require(report.find("{\"metric\":\"temperature\",\"value\":21,\"unit\":\"C\",\"time_ms\":") !=
              std::string::npos, "strange telemetry: " + report);
  watcher.client().publish({"sentinel/bench-7/command", bytes("purple"), 1});
  printed(device, "ignored: ");
  watcher.client().publish(
      {"sentinel/bench-7/command", bytes(R"({"cmd":"led","led":"red","on":true})"), 1});
  CHECK_EQ(printed(device, "command: "), "command: red on");
  device.signal(SIGTERM);
  CHECK_EQ(device.wait(), 0);
  watcher.wait_for("sentinel/bench-7/status offline");
}

TEST_CASE("a device that vanishes is reported by its last will") {
  const nktest::MiniBroker broker;
  Watcher watcher(broker);
  {
    nktest::Process device = start_device(broker);
    watcher.wait_for("sentinel/bench-7/status online");
  }   // killed, without a goodbye
  watcher.wait_for("sentinel/bench-7/status offline");
  Watcher late(broker);   // the will was retained, so somebody who comes later learns it, too
  late.wait_for("sentinel/bench-7/status offline*");
}

TEST_CASE("an old retained command is not obeyed") {
  const nktest::MiniBroker broker;
  Watcher watcher(broker);
  watcher.client().publish(
      {"sentinel/bench-7/command", bytes(R"({"cmd":"led","led":"red","on":true})"), 1, true});
  watcher.wait_for("sentinel/bench-7/command");
  nktest::Process device = start_device(broker);
  printed(device, "ignored: a retained command");
}

TEST_CASE("the same over TLS") {
  const nktest::TempDir dir;
  nktest::make_test_certs(dir);
  const nktest::MiniBroker broker({"--cert", dir.file("server.pem"), "--key", dir.file("server.key")});
  const auto context = nk::TlsContext::client(dir.file("ca.pem"));
  Watcher watcher(nk::TlsStream::connect(context, nk::tcp_connect("127.0.0.1", broker.port()), "localhost"));
  const nktest::Process device = start_device(broker, dir.file("ca.pem"));
  watcher.wait_for("sentinel/bench-7/telemetry ");
}

TEST_MAIN()
