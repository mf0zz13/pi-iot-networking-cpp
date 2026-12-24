// M21 — Log lines for humans and for journald. A systemd service only has to write to stderr; a line that
// starts with "<4>" is stored with priority 4 (warning), so `journalctl -p warning` can find it.
#pragma once
#include <unistd.h>

#include <atomic>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <string_view>

namespace nk {

// The numbers are the priorities that syslog has used since the 1980s: smaller is worse.
enum class LogLevel { Error = 3, Warning = 4, Info = 6, Debug = 7 };

namespace detail {
inline std::atomic<LogLevel> max_log_level{LogLevel::Info};
}

// Messages less important than `level` are discarded. The default is Info.
inline void set_log_level(LogLevel level) { detail::max_log_level = level; }

inline void log(LogLevel level, std::string_view message) {
  // TODO 1: one message, one line, one write().
  //   - Return at once if `level` is less important than detail::max_log_level (a higher number).
  //   - Start the line with "<N>", N being the number of the level, but only if the environment
  //     variable JOURNAL_STREAM exists (std::getenv). In a terminal the prefix is only noise.
  //   - Append the message, with every '\n' and '\r' replaced by a space, then one '\n'.
  //   - Hand the whole line to ONE ::write() on STDERR_FILENO. Ignore its result.
  (void)level, (void)message;   // delete this line
  throw std::logic_error("TODO 1: log");
}

}  // namespace nk
