// The device from module 22 behind your proxy, on a line that is slow or silent.
#include "rig.hpp"

using namespace rig;

TEST_CASE("slow, and in small pieces: online all the same") {
  Scene s;
  s.proxy.order("delay 50");
  s.proxy.order("chop 100");
  s.sentinel.shows("green");
  s.readings(3);
  s.judge(3);
}

TEST_CASE("a stalled line: the device notices, saves, comes back, and nothing is missing") {
  Scene s;
  s.readings(2);
  s.proxy.order("stall");
  s.sentinel.logged("Online --ConnectionLost--> Backoff");
  s.sentinel.on_card(1);
  s.proxy.order("clear");
  s.sentinel.shows("green");
  s.readings(4);
  s.judge(5);                               // 2 + 4, and one of them may be a repetition
}

TEST_MAIN()
