// M21 — Telling systemd how we are doing. The protocol is one short text datagram, such as "READY=1" or
// "WATCHDOG=1", to the Unix socket named in $NOTIFY_SOCKET. That is little enough to write
// ourselves instead of depending on libsystemd.
#pragma once
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <system_error>

#include "nk/unique_fd.hpp"

namespace nk {

// Returns true if the message was handed over. False is normal when you start the program by hand:
// there is no systemd listening, and that must not stop the device. So this never throws.
//   sd_notify("READY=1")      start-up is complete (Type=notify services)
//   sd_notify("WATCHDOG=1")   still alive (services with WatchdogSec=)
//   sd_notify("STOPPING=1")   shutting down on purpose
inline bool sd_notify(std::string_view state) {
  // TODO 2: one datagram to the socket that $NOTIFY_SOCKET names. Return false for every problem.
  //   - No variable: false. The path must have at least 2 characters, fit into
  //     sockaddr_un::sun_path with room for a zero byte, and start with '/' or '@'.
  //   - Fill a sockaddr_un (AF_UNIX) with the path. The address length is
  //     offsetof(sockaddr_un, sun_path) + the number of bytes of the name:
  //       '/' : a file. Its terminating zero counts, so path.size() + 1.
  //       '@' : an abstract name. Replace the '@' by '\0' and count exactly path.size().
  //   - A UniqueFd around socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0), then sendto() with
  //     MSG_NOSIGNAL. True only if all of `state` was sent.
  (void)state;   // delete this line
  throw std::logic_error("TODO 2: sd_notify");
}

// How often to send "WATCHDOG=1", or nullopt if no watchdog is watching this process. systemd kills
// the service after WATCHDOG_USEC microseconds of silence. We aim for half of that, so that one
// late message is not fatal.
inline std::optional<std::chrono::milliseconds> watchdog_interval() {
  auto read_number = [](const char* name) -> std::optional<std::uint64_t> {
    const char* text = std::getenv(name);
    if (text == nullptr) return std::nullopt;
    const char* end = text + std::strlen(text);
    std::uint64_t value = 0;
    const auto [stopped, error] = std::from_chars(text, end, value);
    if (error != std::errc{} || stopped != end) return std::nullopt;
    return value;
  };

  // TODO 3: read_number("WATCHDOG_USEC") gives the limit in microseconds, or nullopt.
  //   - Missing, unreadable or 0: nobody is watching, return nullopt.
  //   - If WATCHDOG_PID exists, it must be our own ::getpid(); otherwise return nullopt.
  //   - Return HALF of the limit in milliseconds, but at least 1 ms.
  (void)read_number;   // delete this line
  throw std::logic_error("TODO 3: watchdog_interval");
}

}  // namespace nk
