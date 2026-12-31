// The rules of an SNP conversation, seen from the node (the Pi). No sockets in here: frames go
// in, replies come out. That is why the tests can check it without a network.
#pragma once
#include <cmath>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"
#include "nk/framing.hpp"
#include "nk/gpio.hpp"
#include "nk/sensor.hpp"

// ---- given: what the payloads look like (see the SNP specification in lesson 13) -------------

inline nk::Bytes text_payload(std::string_view text) {
  return nk::ByteWriter().text(text).take();
}

// u64 time in Unix milliseconds | i32 value in thousandths | metric name to the end
inline nk::Bytes telemetry_payload(const nk::Reading& reading) {
  const auto thousandths = static_cast<std::int32_t>(std::lround(reading.value * 1000));
  return nk::ByteWriter()
      .u64(static_cast<std::uint64_t>(reading.unix_ms))
      .u32(static_cast<std::uint32_t>(thousandths))   // two's complement, as in module 04
      .text(reading.metric)
      .take();
}

inline nk::Reading parse_telemetry(nk::ByteView payload) {
  nk::ByteReader reader(payload);
  nk::Reading reading;
  reading.unix_ms = static_cast<std::int64_t>(reader.u64());
  reading.value = nk::sign_extend(reader.u32(), 32) / 1000.0;
  reading.metric = nk::to_text(reader.bytes(reader.remaining()));
  reading.unit = "C";
  return reading;
}

// ---- the conversation ------------------------------------------------------------------------

class NodeSession {
 public:
  NodeSession(nk::OutputPin& red, nk::OutputPin& yellow, nk::OutputPin& green)
      : red_(red), yellow_(yellow), green_(green) {}

  // True once the hub has said Hello. Only then may the node send telemetry.
  bool ready() const { return ready_; }

  // Takes one frame from the hub and returns the node's answer. Throws ParseError if the hub
  // broke the rules; the caller then closes the connection.
  nk::Frame handle(const nk::Frame& frame) {
    // TODO 7: follow the conversation rules in the SNP specification (lesson 13).
    //   - Before the first Hello: only Hello is allowed. Answer it with a Hello whose payload is
    //     the text "sentinel", and remember that the session is now ready.
    //   - Ready: Ping -> Pong with the same payload. Command -> apply_command(), then Ack with an
    //     empty payload if it worked, or Error with the text "unknown command" if it did not.
    //   - Anything else breaks the rules: throw nk::ParseError.
    (void)frame;   // delete this line; it only keeps the compiler quiet about the unused name
    throw std::logic_error("TODO 7: answer one frame");
  }

 private:
  // Given. Understands "red on", "red off", and the same for yellow and green, exactly like
  // that. Returns false, and changes nothing, for any other text.
  bool apply_command(std::string_view command) {
    const std::size_t space = command.find(' ');
    if (space == std::string_view::npos) return false;
    const std::string_view colour = command.substr(0, space);
    const std::string_view action = command.substr(space + 1);
    if (action != "on" && action != "off") return false;

    nk::OutputPin* pin = nullptr;
    if (colour == "red") pin = &red_;
    if (colour == "yellow") pin = &yellow_;
    if (colour == "green") pin = &green_;
    if (pin == nullptr) return false;
    pin->set(action == "on");
    return true;
  }

  nk::OutputPin& red_;
  nk::OutputPin& yellow_;
  nk::OutputPin& green_;
  bool ready_ = false;
};
