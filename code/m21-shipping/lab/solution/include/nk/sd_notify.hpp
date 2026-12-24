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
  const char* variable = std::getenv("NOTIFY_SOCKET");
  if (variable == nullptr) return false;
  const std::string_view path = variable;

  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  if (path.size() < 2 || path.size() >= sizeof address.sun_path) return false;
  if (path[0] != '/' && path[0] != '@') return false;
  std::memcpy(address.sun_path, path.data(), path.size());
  std::size_t length = offsetof(sockaddr_un, sun_path) + path.size();
  if (path[0] == '@') {
    // An "abstract" socket: a name in the kernel, not a file. The real name starts with a zero
    // byte, written as @ in the variable. Its exact length matters: every byte we pass counts as
    // part of the name, so no terminating zero here.
    address.sun_path[0] = '\0';
  } else {
    length += 1;  // a file path does include its terminating zero
  }

  const UniqueFd fd(::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) return false;
  const ssize_t sent = ::sendto(fd.get(), state.data(), state.size(), MSG_NOSIGNAL,
                                reinterpret_cast<const sockaddr*>(&address),
                                static_cast<socklen_t>(length));
  return sent == static_cast<ssize_t>(state.size());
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

  const auto microseconds = read_number("WATCHDOG_USEC");
  if (!microseconds || *microseconds == 0) return std::nullopt;
  // Child processes inherit the variables. WATCHDOG_PID says which process is really meant.
  if (std::getenv("WATCHDOG_PID") != nullptr &&
      read_number("WATCHDOG_PID") != static_cast<std::uint64_t>(::getpid()))
    return std::nullopt;
  // At least 1 ms: an interval of 0 would switch a timer off instead of making it fast.
  return std::chrono::milliseconds(std::max<std::uint64_t>(1, *microseconds / 2000));
}

}  // namespace nk
