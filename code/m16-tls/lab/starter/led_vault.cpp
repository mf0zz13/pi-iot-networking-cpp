// GIVEN, and finished: it works as soon as your two headers do.
// An LED desk that opens only for people it can identify. Both sides show a certificate.
//   led_vault serve CERT_DIR [BIND_ADDRESS [PORT]]       default: 127.0.0.1 5443
//   led_vault ask   CERT_DIR HOST PORT COMMAND...        for example: "green on" "temp"
// CERT_DIR holds ca.pem, server.pem, server.key (to serve), client.pem, client.key (to ask).
//
// Commands: green on, green off, yellow on, yellow off, temp
// The red LED is not for visitors. It says: the last one was refused.
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "nk/bench.hpp"
#include "nk/connect.hpp"
#include "nk/framing.hpp"
#include "nk/stream.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nk/tls.hpp"

using namespace std::chrono_literals;

// Lines on top of any Stream. It neither knows nor cares that this one is encrypted.
class LineTalk {
 public:
  explicit LineTalk(nk::Stream& stream) : stream_(stream) {}

  void say(const std::string& line) { stream_.write_all(nk::as_bytes(line + "\n")); }

  // The next line, or nullopt when the peer has said goodbye.
  std::optional<std::string> hear() {
    while (true) {
      if (auto line = lines_.next()) return line;
      const std::size_t count = stream_.read_some(buffer_);
      if (count == 0) return std::nullopt;
      lines_.feed(nk::ByteView(buffer_).first(count));
    }
  }

 private:
  nk::Stream& stream_;
  nk::LineDecoder lines_{128};
  std::array<std::uint8_t, 256> buffer_{};
};

std::string obey(const std::string& command, nk::Bench& bench) {
  if (command == "green on" || command == "green off") {
    bench.green->set(command == "green on");
  } else if (command == "yellow on" || command == "yellow off") {
    bench.yellow->set(command == "yellow on");
  } else if (command == "temp") {
    const nk::Reading reading = bench.temperature->read();
    return "OK " + std::to_string(reading.value) + " " + reading.unit;
  } else {
    return "ERR unknown command";
  }
  return "OK " + command;
}

void serve(const std::string& dir, const std::string& address, std::uint16_t port) {
  nk::TlsContext context = nk::TlsContext::server(dir + "/server.pem", dir + "/server.key");
  context.require_client_certificate(dir + "/ca.pem");
  nk::Bench bench = nk::open_bench();
  const nk::UniqueFd listener = nk::tcp_listen(port, address);
  std::cout << "Listening on " << address << ":" << nk::local_port(listener.get()) << std::endl;

  while (true) {
    nk::Accepted visitor = nk::tcp_accept(listener.get());
    const std::string from = visitor.peer.to_string();
    // Before the handshake: a visitor who connects and says nothing must not block the others.
    nk::set_io_timeout(visitor.fd.get(), 5s);
    std::unique_ptr<nk::TlsStream> stream;
    try {
      stream = nk::TlsStream::accept(context, std::move(visitor.fd));
    } catch (const std::runtime_error& problem) {
      bench.red->set(true);
      std::cout << "refused " << from << ": " << problem.what() << std::endl;
      continue;
    }
    bench.red->set(false);
    const std::string name = stream->peer_common_name();   // from the certificate, so it is proven
    std::cout << name << " arrived from " << from << std::endl;
    try {
      LineTalk talk(*stream);
      talk.say("Hello " + name);
      while (const auto command = talk.hear()) {
        const std::string answer = obey(*command, bench);
        std::cout << name << ": " << *command << " -> " << answer << std::endl;
        talk.say(answer);
      }
      std::cout << name << " left" << std::endl;
    } catch (const std::runtime_error& problem) {
      std::cout << name << " was lost: " << problem.what() << std::endl;
    }
  }
}

void ask(const std::string& dir, const std::string& host, std::uint16_t port,
         const std::vector<std::string>& commands) {
  nk::TlsContext context = nk::TlsContext::client(dir + "/ca.pem");
  context.use_certificate(dir + "/client.pem", dir + "/client.key");
  nk::UniqueFd fd = nk::tcp_connect_timeout(host, port, 5s);
  nk::set_io_timeout(fd.get(), 5s);
  const auto stream = nk::TlsStream::connect(context, std::move(fd), host);
  LineTalk talk(*stream);
  const auto greeting = talk.hear();
  if (!greeting) throw std::runtime_error("the server hung up");
  std::cout << *greeting << "\n";
  for (const std::string& command : commands) {
    talk.say(command);
    const auto answer = talk.hear();
    if (!answer) throw std::runtime_error("the server hung up");
    std::cout << *answer << "\n";
  }
}

int main(int argc, char** argv) {
  const std::vector<std::string> words(argv + 1, argv + argc);
  try {
    if (words.size() >= 2 && words.size() <= 4 && words[0] == "serve") {
      const std::string address = words.size() > 2 ? words[2] : "127.0.0.1";
      const int port = words.size() > 3 ? std::stoi(words[3]) : 5443;
      serve(words[1], address, static_cast<std::uint16_t>(port));
      return 0;
    }
    if (words.size() >= 5 && words[0] == "ask") {
      ask(words[1], words[2], static_cast<std::uint16_t>(std::stoi(words[3])),
          {words.begin() + 4, words.end()});
      return 0;
    }
  } catch (const std::exception& problem) {
    std::cerr << "led_vault: " << problem.what() << "\n";
    return 1;
  }
  std::cerr << "usage: led_vault serve CERT_DIR [BIND_ADDRESS [PORT]]\n"
               "       led_vault ask CERT_DIR HOST PORT COMMAND...\n";
  return 2;
}
