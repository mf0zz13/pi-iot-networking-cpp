// The device from module 22 behind your proxy, on a line that breaks or damages bytes.
#include "rig.hpp"

using namespace rig;

TEST_CASE("cut, and the door stays shut for a while: nothing is missing") {
  Scene s;
  s.readings(2);
  s.proxy.order("refuse");
  s.proxy.order("cut");
  s.sentinel.logged("Online --ConnectionLost--> Backoff");
  s.sentinel.logged("Connection refused");
  s.sentinel.on_card(2);
  s.proxy.order("clear");
  s.sentinel.shows("green");
  s.readings(4);
  s.judge(5);                               // 2 + 4, and one of them may be a repetition
}

TEST_CASE("damaged bytes: TLS notices, and no wrong reading ever arrives") {
  Scene s;
  s.readings(2);
  s.proxy.order("corrupt 200");
  s.sentinel.logged("Online --ConnectionLost--> Backoff");
  s.proxy.order("clear");
  s.sentinel.shows("green");
  s.readings(4);
  s.judge(5);                               // it compares the values, not only the number
}

TEST_MAIN()
