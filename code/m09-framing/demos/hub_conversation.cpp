// The hub's side of an SNP conversation, reduced to its rules. No sockets, no bytes:
// we play a list of incoming messages and watch the state change.
#include <iostream>
#include <stdexcept>
#include <string>

#include "nk/bytes.hpp"

enum class MsgType { Hello = 1, Ack, Telemetry, Command, Ping, Pong, Error };

enum class HubState { WaitingForHello, Idle, WaitingForReply };

const char* name(HubState state) {
  switch (state) {
    case HubState::WaitingForHello: return "WaitingForHello";
    case HubState::Idle: return "Idle";
    case HubState::WaitingForReply: return "WaitingForReply";
  }
  return "?";
}

class HubSession {
 public:
  HubState state() const { return state_; }

  // Our own choice: SNP would also allow several commands before the first answer.
  void command_sent() {
    if (state_ != HubState::Idle) throw std::logic_error("one command at a time");
    state_ = HubState::WaitingForReply;
  }

  // The same message can be fine in one state and a broken rule in another.
  void received(MsgType type) {
    if (state_ == HubState::WaitingForHello) {
      if (type != MsgType::Hello) throw nk::ParseError("expected Hello first");
      state_ = HubState::Idle;
      return;
    }
    if (type == MsgType::Telemetry) return;   // welcome at any time, changes nothing
    const bool reply = type == MsgType::Ack || type == MsgType::Error;
    if (reply && state_ == HubState::WaitingForReply) {
      state_ = HubState::Idle;
      return;
    }
    throw nk::ParseError("message does not fit the conversation");
  }

 private:
  HubState state_ = HubState::WaitingForHello;
};

int main() {
  HubSession hub;
  const auto receive = [&hub](const std::string& label, MsgType type) {
    try {
      hub.received(type);
      std::cout << "received " << label << " -> " << name(hub.state()) << "\n";
    } catch (const nk::ParseError& problem) {
      std::cout << "received " << label << " -> close: " << problem.what() << "\n";
    }
  };

  receive("Hello    ", MsgType::Hello);
  receive("Telemetry", MsgType::Telemetry);
  hub.command_sent();
  std::cout << "sent     Command   -> " << name(hub.state()) << "\n";
  receive("Telemetry", MsgType::Telemetry);   // not the reply!
  receive("Ack      ", MsgType::Ack);
  receive("Ack      ", MsgType::Ack);         // nobody asked
}
