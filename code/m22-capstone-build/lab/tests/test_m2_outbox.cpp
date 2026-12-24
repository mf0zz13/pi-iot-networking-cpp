// Milestone 2: measure, and keep the readings.
#include "outbox.hpp"
#include "rig.hpp"

using namespace rig;

namespace {
std::string show(const std::optional<std::string>& reading) { return reading.value_or("(nothing)"); }
}  // namespace

TEST_CASE("outbox: oldest first, one at a time, and only the right acknowledgement removes it") {
  const TempDir dir;
  Outbox outbox(dir.file("spool"), 100);
  CHECK_EQ(show(outbox.next()), "(nothing)");
  outbox.add("a");
  outbox.add("b");
  CHECK_EQ(show(outbox.next()), "a");
  CHECK_EQ(show(outbox.next()), "a");           // asking does not change anything
  outbox.sent(7);
  CHECK_EQ(show(outbox.next()), "(nothing)");   // one is on its way
  CHECK_EQ(outbox.acknowledged(6), false);      // somebody else's packet
  CHECK_EQ(outbox.size(), std::size_t{2});
  CHECK_EQ(outbox.acknowledged(7), true);
  CHECK_EQ(show(outbox.next()), "b");
  CHECK_EQ(outbox.acknowledged(7), false);      // the same acknowledgement again
  CHECK_EQ(outbox.size(), std::size_t{1});
}

TEST_CASE("outbox: a lost connection means: send the same reading again") {
  const TempDir dir;
  Outbox outbox(dir.file("spool"), 100);
  outbox.add("a");
  outbox.sent(1);
  outbox.connection_lost();
  CHECK_EQ(show(outbox.next()), "a");
  CHECK_EQ(outbox.acknowledged(1), false);      // an echo from the old connection
  CHECK_EQ(outbox.size(), std::size_t{1});
}

TEST_CASE("outbox: while the broker answers, the card is left alone") {
  const TempDir dir;
  Outbox outbox(dir.file("spool"), 100);
  outbox.add("a");
  CHECK_EQ(outbox.save(true), std::size_t{0});
  CHECK_EQ(outbox.on_card(), std::size_t{0});
  CHECK_EQ(outbox.save(false), std::size_t{1});
  CHECK_EQ(outbox.on_card(), std::size_t{1});
  outbox.add("b");
  CHECK_EQ(outbox.save(true), std::size_t{1});  // the card is in use, and the order must stay
}

TEST_CASE("outbox: readings move to the card while one of them is on its way") {
  const TempDir dir;
  Outbox outbox(dir.file("spool"), 100);
  outbox.add("a");
  outbox.add("b");
  outbox.sent(3);
  outbox.save(false);
  CHECK_EQ(show(outbox.next()), "(nothing)");
  CHECK_EQ(outbox.acknowledged(3), true);
  CHECK_EQ(show(outbox.next()), "b");
}

TEST_CASE("outbox: what is saved survives a restart, and what is confirmed and saved does not return") {
  const TempDir dir;
  {
    Outbox outbox(dir.file("spool"), 100);
    for (const char* reading : {"a", "b", "c"}) outbox.add(reading);
    outbox.save(false);
    outbox.sent(1);
    outbox.acknowledged(1);
    outbox.save(true);
  }
  Outbox outbox(dir.file("spool"), 100);
  CHECK_EQ(outbox.size(), std::size_t{2});
  CHECK_EQ(show(outbox.next()), "b");
}

TEST_CASE("outbox: a full card gives up the oldest reading, also when that one is on its way") {
  const TempDir dir;
  Outbox outbox(dir.file("spool"), 2);
  outbox.add("a");
  outbox.add("b");
  outbox.save(false);
  outbox.sent(5);                               // "a"
  outbox.add("c");
  outbox.save(false);                           // no room: "a" goes
  CHECK_EQ(outbox.dropped(), std::size_t{1});
  CHECK_EQ(outbox.acknowledged(5), false);      // too late, and "b" must not pay for it
  CHECK_EQ(show(outbox.next()), "b");
  CHECK_EQ(outbox.size(), std::size_t{2});
}

TEST_CASE("the program measures without a broker, and its readings survive a kill") {
  Sentinel::milestone = '2';
  const TempDir dir;
  const Pairs pairs = settings(dir, unused_port());
  {
    Sentinel sentinel(dir, pairs);
    sentinel.logged("bench-7, version dev, 0 readings from last time");
    sentinel.on_card(3);
    sentinel.signal(SIGUSR1);                   // the button
    sentinel.logged("button: temperature 2");
  }                                             // SIGKILL
  Sentinel sentinel(dir, pairs);
  const std::string line = sentinel.logged("readings from last time");
  const int kept = std::stoi(line.substr(line.find("dev, ") + 5));
  if (kept < 3) sentinel.complain("at least 3 readings were on the card, but the next start found " + std::to_string(kept));
  sentinel.stop();
}

TEST_MAIN()
