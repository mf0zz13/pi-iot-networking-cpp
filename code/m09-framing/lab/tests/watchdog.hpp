// If a call of yours never returns, say so instead of waiting for ever.
#pragma once
#include <signal.h>
#include <unistd.h>

#include <cstring>
#include <iostream>

class Watchdog {
 public:
  explicit Watchdog(const char* message) {
    std::cout << std::flush;   // show the results so far, even if this test hangs
    text() = message;
    ::signal(SIGALRM, [](int) {
      for (const char* part : {"  FAIL  still not finished after 10 seconds. ", text(), "\n"}) {
        if (::write(STDOUT_FILENO, part, std::strlen(part)) < 0) break;
      }
      ::_exit(1);
    });
    ::alarm(10);
  }
  ~Watchdog() { ::alarm(0); }
  Watchdog(const Watchdog&) = delete;
  Watchdog& operator=(const Watchdog&) = delete;

 private:
  static const char*& text() {
    static const char* message = "";
    return message;
  }
};
