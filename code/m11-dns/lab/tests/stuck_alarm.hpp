// Ends a test program whose parser never returns, and says why.
#pragma once
#include <signal.h>
#include <unistd.h>

#include <iostream>

// A parser that follows pointers in a circle never returns. While a StuckAlarm exists, the kernel
// interrupts the program after five seconds, and we can say what happened.
class StuckAlarm {
 public:
  StuckAlarm() {
    std::cout << std::unitbuf;   // show every line at once, also if the program ends abruptly
    ::signal(SIGALRM, [](int) {
      const char text[] = "  FAIL  the parser did not finish within 5 seconds: it goes round in circles.\n"
                          "        Look at the check on compression pointers (TODO 3).\n";
      const ssize_t ignored = ::write(STDOUT_FILENO, text, sizeof text - 1);
      ::_exit(ignored > 0 ? 1 : 2);
    });
    ::alarm(5);
  }
  ~StuckAlarm() { ::alarm(0); }
  StuckAlarm(const StuckAlarm&) = delete;
  StuckAlarm& operator=(const StuckAlarm&) = delete;
};
