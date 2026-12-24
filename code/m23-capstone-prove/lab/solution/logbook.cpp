// GIVEN. Keeps the ledger of a real device: listens to its readings, writes them down and reports
// every hole. Run it on a machine that keeps its power while you pull the plug of the Pi.
//   logbook HOST PORT DEVICE INTERVAL_S FILE.csv [CA_FILE]
//   MQTT_USER and MQTT_PASSWORD come from the environment. Without CA_FILE there is no TLS, and that
//   is allowed only for a broker on this machine.
// Ctrl-C prints the result. Exit code 0: no hole and nothing late.
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>

#include "ledger.hpp"
#include "nk/backoff.hpp"
#include "nk/connect.hpp"
#include "nk/json.hpp"
#include "nk/mqtt.hpp"
#include "nk/signals.hpp"
#include "nk/stream.hpp"
#include "nk/tcp.hpp"
#include "nk/tls.hpp"

using namespace std::chrono_literals;

std::string clock_text(std::int64_t unix_ms) {
  const std::time_t seconds = static_cast<std::time_t>(unix_ms / 1000);
  std::tm local{};
  ::localtime_r(&seconds, &local);
  char text[32];
  std::strftime(text, sizeof text, "%m-%d %H:%M:%S", &local);
  return text;
}

std::string from_environment(const char* name) {
  const char* value = std::getenv(name);
  return value == nullptr ? "" : value;
}

int main(int argc, char** argv) {
  if (argc != 6 && argc != 7) {
    std::cerr << "usage: logbook HOST PORT DEVICE INTERVAL_S FILE.csv [CA_FILE]\n";
    return 2;
  }
  const std::string host = argv[1], device = argv[3];
  if (argc == 6 && host != "localhost" && host != "127.0.0.1") {
    std::cerr << "logbook: without a CA file only for a broker on this machine\n";
    return 2;
  }
  try {
    nk::SignalFd signals({SIGINT, SIGTERM});
    const auto port = static_cast<std::uint16_t>(std::stoi(argv[2]));
    Ledger ledger(std::chrono::seconds(std::stoi(argv[4])));
    // The file is the memory of the logbook. After a restart it goes on where it was.
    std::ifstream old(argv[5]);
    for (std::string line; std::getline(old, line);) {
      if (const long long time = std::atoll(line.c_str()); time > 0) ledger.note(time);
    }
    if (ledger.readings() > 0) std::cout << ledger.readings() << " readings from before" << std::endl;
    std::ofstream file(argv[5], std::ios::app);
    if (!file) throw std::runtime_error(std::string("cannot write ") + argv[5]);
    std::optional<nk::TlsContext> tls;
    if (argc == 7) tls = nk::TlsContext::client(argv[6]);

    const auto enter = [&](const nk::MqttMessage& message) {
      try {
        const auto fields = nk::parse_flat_json(nk::to_text(message.payload));
        const std::int64_t time = std::stoll(fields.at("time_ms"));
        const std::size_t holes = ledger.holes().size();
        const auto entry = ledger.note(time);
        if (entry == Ledger::Entry::New) file << time << "," << fields.at("value") << std::endl;
        if (entry == Ledger::Entry::Late) std::cout << "LATE: " << clock_text(time) << std::endl;
        if (ledger.holes().size() > holes) {
          const Ledger::Hole& hole = ledger.holes().back();
          std::cout << "HOLE: nothing between " << clock_text(hole.from_ms) << " and "
                    << clock_text(hole.to_ms) << std::endl;
        }
      } catch (const std::exception& problem) {   // damaged, or not from our device
        std::cout << "not a reading: " << nk::to_text(message.payload).substr(0, 80) << std::endl;
      }
    };

    nk::Backoff backoff(1s, 30s);
    bool stop = false;
    while (!stop) {
      try {
        nk::UniqueFd fd = nk::tcp_connect_timeout(host, port, 5s);
        nk::set_io_timeout(fd.get(), 5s);
        std::unique_ptr<nk::Stream> stream;
        if (tls) stream = nk::TlsStream::connect(*tls, std::move(fd), host);
        else stream = std::make_unique<nk::TcpStream>(std::move(fd));
        nk::MqttOptions options;
        options.client_id = "logbook-" + device;
        options.username = from_environment("MQTT_USER");
        options.password = from_environment("MQTT_PASSWORD");
        options.clean_session = false;            // the broker collects for us while we are away
        nk::MqttClient client(std::move(stream), options);
        client.on_message(enter);
        client.connect();
        client.subscribe("sentinel/" + device + "/telemetry", 1);
        std::cout << "listening to " << device << std::endl;
        backoff.reset();
        while (!(stop = signals.read_signal().has_value())) client.poll(500ms);
        client.disconnect();
      } catch (const std::exception& problem) {
        const auto pause = backoff.next();
        std::cout << problem.what() << ", next try in " << pause.count() << " ms" << std::endl;
        stop = nk::detail::wait_ready(signals.fd(), POLLIN, std::chrono::steady_clock::now() + pause);
      }
    }
    std::cout << "\n" << ledger.readings() << " readings, " << ledger.again() << " of them again, "
              << ledger.late() << " late, " << ledger.holes().size() << " holes\n";
    return ledger.holes().empty() && ledger.late() == 0 ? 0 : 1;
  } catch (const std::exception& problem) {
    std::cerr << "logbook: " << problem.what() << "\n";
    return 1;
  }
}
