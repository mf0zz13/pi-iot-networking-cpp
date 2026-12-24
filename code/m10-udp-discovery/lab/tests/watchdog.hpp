// Ends a test program that hangs, and says why.
#pragma once
#include <signal.h>
#include <unistd.h>

#include <nktest.hpp>

inline int run_with_time_limit(unsigned seconds) {
  ::signal(SIGALRM, [](int) {
    const char text[] =
        "\nSTOPPED: a test hung. Something waits without a limit. Look at udp_receive (TODO 3:\n"
        "poll before recvfrom, and an end time) and find_devices (TODO 8: leave the inner loop\n"
        "when the time is up).\n";
    const ssize_t ignored = ::write(STDOUT_FILENO, text, sizeof text - 1);
    (void)ignored;
    ::_exit(1);
  });
  ::alarm(seconds);
  return nktest::run_all();
}
