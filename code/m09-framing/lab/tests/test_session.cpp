// Tests for NodeSession: does the node follow the conversation rules of the SNP specification?
#include <nktest.hpp>
#include <string>

#include "nk/framing.hpp"
#include "nk/gpio.hpp"
#include "snp_session.hpp"

using nk::Frame;
using nk::MsgType;

struct Rig {
  nk::FakeOutput red, yellow, green;
  NodeSession session{red, yellow, green};

  Frame command(const std::string& text) {
    return session.handle({MsgType::Command, text_payload(text)});
  }
  void hello() { session.handle({MsgType::Hello, text_payload("hub")}); }
};

static void expect_reply(const Frame& reply, MsgType type, const std::string& text) {
  CHECK_EQ(static_cast<int>(reply.type), static_cast<int>(type));
  CHECK_EQ(nk::to_text(reply.payload), text);
}

TEST_CASE("session: Hello is answered with Hello and the node's name") {
  Rig rig;
  CHECK_EQ(rig.session.ready(), false);
  expect_reply(rig.session.handle({MsgType::Hello, text_payload("hub")}), MsgType::Hello, "sentinel");
  CHECK_EQ(rig.session.ready(), true);

  for (const char* name : {"", "two\nlines", "\xff"}) {   // the name is for people: nobody judges it
    Rig other;
    expect_reply(other.session.handle({MsgType::Hello, text_payload(name)}), MsgType::Hello, "sentinel");
  }
}

TEST_CASE("session: nothing works before Hello") {
  for (const MsgType type : {MsgType::Ack, MsgType::Telemetry, MsgType::Command, MsgType::Ping,
                             MsgType::Pong, MsgType::Error}) {
    Rig rig;
    CHECK_THROWS(rig.session.handle({type, text_payload("red on")}), nk::ParseError);
    CHECK_EQ(rig.session.ready(), false);
    CHECK_EQ(rig.red.history().size(), std::size_t{0});   // the LED was not touched
  }
}

TEST_CASE("session: Ping is answered with Pong and the same payload") {
  Rig rig;
  rig.hello();
  expect_reply(rig.session.handle({MsgType::Ping, text_payload("42")}), MsgType::Pong, "42");
  expect_reply(rig.session.handle({MsgType::Ping, {}}), MsgType::Pong, "");
}

TEST_CASE("session: commands switch the LEDs and are acknowledged") {
  Rig rig;
  rig.hello();
  expect_reply(rig.command("red on"), MsgType::Ack, "");
  expect_reply(rig.command("green on"), MsgType::Ack, "");
  CHECK_EQ(rig.red.get(), true);
  CHECK_EQ(rig.yellow.get(), false);
  CHECK_EQ(rig.green.get(), true);
  expect_reply(rig.command("red off"), MsgType::Ack, "");
  CHECK_EQ(rig.red.get(), false);
}

TEST_CASE("session: an unknown command is an Error reply, and the conversation goes on") {
  Rig rig;
  rig.hello();
  for (const char* text : {"purple on", "red", "red blink", ""}) {
    expect_reply(rig.command(text), MsgType::Error, "unknown command");
  }
  expect_reply(rig.command("yellow on"), MsgType::Ack, "");
  CHECK_EQ(rig.yellow.get(), true);
}

TEST_CASE("session: messages that a hub may not send break the rules") {
  for (const MsgType type : {MsgType::Hello, MsgType::Ack, MsgType::Telemetry, MsgType::Pong,
                             MsgType::Error}) {
    Rig rig;
    rig.hello();
    CHECK_THROWS(rig.session.handle({type, {}}), nk::ParseError);
  }
}

TEST_MAIN()
