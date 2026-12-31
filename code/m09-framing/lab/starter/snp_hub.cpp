// GIVEN. The other side: connects to a node, sends commands and prints everything the node says.
//   snp_hub ADDRESS PORT [COMMAND...]      for example: snp_hub 127.0.0.1 7009 "red on"
// Runs until Ctrl-C, or until the node hangs up.
#include <array>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "nk/framing.hpp"
#include "nk/tcp.hpp"
#include "port.hpp"
#include "snp_session.hpp"

// The class from lesson 12: what may the node send now?
enum class HubState { WaitingForHello, Idle, WaitingForReply };

class HubSession {
 public:
  HubState state() const { return state_; }

  void command_sent() {
    if (state_ != HubState::Idle) throw std::logic_error("one command at a time");
    state_ = HubState::WaitingForReply;
  }

  // Throws ParseError if the node breaks the rules. run() then ends, and the connection with it.
  void received(nk::MsgType type) {
    if (state_ == HubState::WaitingForHello) {
      if (type != nk::MsgType::Hello) throw nk::ParseError("SNP: expected Hello first");
      state_ = HubState::Idle;
      return;
    }
    if (type == nk::MsgType::Telemetry) return;   // welcome at any time, also before an answer
    const bool reply = type == nk::MsgType::Ack || type == nk::MsgType::Error;
    if (!reply || state_ != HubState::WaitingForReply) throw nk::ParseError("SNP: message not allowed here");
    state_ = HubState::Idle;
  }

 private:
  HubState state_ = HubState::WaitingForHello;
};

void print(const nk::Frame& frame) {
  switch (frame.type) {
    case nk::MsgType::Hello:
      std::cout << "Hello from " << nk::to_text(frame.payload);
      break;
    case nk::MsgType::Telemetry: {
      const nk::Reading reading = parse_telemetry(frame.payload);
      std::cout << "Telemetry " << reading.metric << " " << std::fixed << std::setprecision(3)
                << reading.value << " " << reading.unit << " at " << reading.unix_ms;
      break;
    }
    case nk::MsgType::Ack:
      std::cout << "Ack";
      break;
    case nk::MsgType::Error:
      std::cout << "Error: " << nk::to_text(frame.payload);
      break;
    default:
      std::cout << "type " << static_cast<int>(frame.type);
  }
  std::cout << std::endl;
}

void run(const std::string& address, std::uint16_t port, const std::vector<std::string>& commands) {
  const nk::UniqueFd node = nk::tcp_connect(address, port);
  nk::set_io_timeout(node.get(), std::chrono::seconds(10));   // telemetry comes every 2 seconds
  nk::send_all(node.get(), nk::encode_frame({nk::MsgType::Hello, text_payload("hub")}));

  HubSession session;
  nk::FrameDecoder decoder;
  std::array<std::uint8_t, 2048> chunk{};
  std::size_t next_command = 0;
  while (true) {
    const std::size_t count = nk::recv_some(node.get(), chunk);
    if (count == 0) break;
    decoder.feed(nk::ByteView(chunk).first(count));
    while (const auto frame = decoder.next()) {
      print(*frame);
      session.received(frame->type);
      // This hub waits for each answer before it sends the next command. SNP doesn't ask for that.
      if (session.state() == HubState::Idle && next_command < commands.size()) {
        std::cout << "> " << commands[next_command] << std::endl;
        const nk::Frame command{nk::MsgType::Command, text_payload(commands[next_command])};
        nk::send_all(node.get(), nk::encode_frame(command));
        session.command_sent();
        ++next_command;
      }
    }
  }
  std::cout << "the node has hung up" << std::endl;
}

int main(int argc, char** argv) {
  const auto port = argc > 2 ? parse_port(argv[2]) : std::nullopt;
  if (!port) {
    std::cerr << "usage: snp_hub ADDRESS PORT [COMMAND...]\n";
    return 2;
  }
  try {
    run(argv[1], *port, {argv + 3, argv + argc});
  } catch (const std::exception& problem) {
    std::cerr << "snp_hub: " << problem.what() << "\n";
    return 1;
  }
}
