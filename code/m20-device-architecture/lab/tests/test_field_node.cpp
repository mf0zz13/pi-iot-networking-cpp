// The whole thing: field_node on your three headers, with a broker that goes away and comes back.
#include <algorithm>
#include <chrono>
#include <csignal>
#include <thread>

#include "helpers.hpp"

#include "nk/mqtt.hpp"
#include "nk/stream.hpp"
#include "nk/tcp.hpp"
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

// A broker for one client, made by hand. mini_broker.py is too polite: this one can hang up in the
// middle of a conversation, at exactly the moment we choose.
class RudeBroker {
 public:
  RudeBroker() : listener_(nk::tcp_listen(0)) { nk::set_io_timeout(listener_.get(), 5s); }
  std::uint16_t port() const { return nk::local_port(listener_.get()); }

  // Lets the device in, and confirms everything until its first reading. Returns that reading.
  std::string welcome() {
    client_ = nk::tcp_accept(listener_.get()).fd;
    nk::set_io_timeout(client_.get(), 5s);
    nk::MqttDecoder decoder;
    while (true) {
      while (const auto packet = decoder.next()) {
        if (packet->type == 1) nk::send_all(client_.get(), nk::Bytes{0x20, 2, 0, 0});   // CONNACK
        if (packet->type == 8) {                                                       // SUBACK
          nk::send_all(client_.get(), nk::Bytes{0x90, 3, packet->body.at(0), packet->body.at(1), 1});
        }
        if (packet->type != 3) continue;
        const auto [message, id] = nk::parse_publish(*packet);
        nk::send_all(client_.get(), nk::encode_puback(id));
        last_id_ = id;
        if (message.topic.ends_with("/telemetry")) return nk::to_text(message.payload);
      }
      std::uint8_t buffer[4096];
      const std::size_t count = nk::recv_some(client_.get(), buffer);
      require(count > 0, "field_node closed the connection before it sent a reading");
      decoder.feed(std::span(buffer).first(count));
    }
  }

  // Sends two commands and closes at once. The first answer still goes out, into the void. By the
  // second one the kernel knows that nobody is there, so sending it fails. In between stands the
  // PUBACK for the first answer, because field_node sends one reading at a time.
  void command_twice_and_vanish(const std::string& topic, const std::string& json) {
    const nk::Bytes command = nk::encode_publish({topic, nk::Bytes(json.begin(), json.end()), 0, false}, 0);
    nk::Bytes all = command;
    const nk::Bytes confirmed = nk::encode_puback(static_cast<std::uint16_t>(last_id_ + 1));
    all.insert(all.end(), confirmed.begin(), confirmed.end());
    all.insert(all.end(), command.begin(), command.end());
    nk::send_all(client_.get(), all);
    client_.reset();
  }

 private:
  nk::UniqueFd listener_, client_;
  std::uint16_t last_id_ = 0;
};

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

// The answer to a command cannot be sent, and field_node finds out while MqttClient is still in the
// middle of handling that command. SAN=1 shows it if the program destroys the client right there.
TEST_CASE("the broker vanishes in the middle of a command: the reading waits for the next connection") {
  const nktest::TempDir dir;
  RudeBroker broker;
  write_file(dir.file("conf"), "device_id = bench-7\nbroker = 127.0.0.1\nport = " + std::to_string(broker.port()) +
                                   "\ninterval_s = 3600\nspool_file = " + dir.file("spool") + "\n");
  nktest::Process node = start_node(dir.file("conf"));
  printed(node, "Booting --BootOk--> Connecting");
  broker.welcome();
  node.signal(SIGSTOP);   // so that both commands and the end arrive together
  broker.command_twice_and_vanish("sentinel/bench-7/command", R"({"cmd":"report"})");
  node.signal(SIGCONT);
  printed(node, "Online --ConnectionLost--> Backoff");
  // The simulated sensor says 21, 21.209, 21.416. The first two have been confirmed.
  const std::string again = broker.welcome();
  require(again.find("\"value\":21.416,") != std::string::npos,
          "the reading of the second command should arrive over the next connection, not: " + again);
  node.signal(SIGTERM);
  CHECK_EQ(node.wait(), 0);
}

TEST_MAIN()
