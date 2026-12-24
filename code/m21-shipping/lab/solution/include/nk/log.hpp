// M21 — Log lines for humans and for journald. A systemd service only has to write to stderr; a line that
// starts with "<4>" is stored with priority 4 (warning), so `journalctl -p warning` can find it.
#pragma once
#include <unistd.h>

#include <atomic>
#include <cstdlib>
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
  if (level > detail::max_log_level.load()) return;
  std::string line;
  // systemd sets JOURNAL_STREAM when stderr goes to the journal. In a terminal the prefix would
  // only be noise.
  if (std::getenv("JOURNAL_STREAM") != nullptr)
    line = "<" + std::to_string(static_cast<int>(level)) + ">";
  // One message is one line. If text from the network could contain a newline, a stranger could
  // write lines into our log that look like our own.
  for (const char c : message) line += (c == '\n' || c == '\r') ? ' ' : c;
  line += '\n';
  // A single write() for the whole line keeps lines from different threads apart. There is nowhere
  // left to report a failure to, so we ignore it.
  [[maybe_unused]] const ssize_t written = ::write(STDERR_FILENO, line.data(), line.size());
}

}  // namespace nk
