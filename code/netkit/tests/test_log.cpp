#include <nktest.hpp>
#include <unistd.h>

#include "nk/log.hpp"

using namespace nk;

namespace {
// Runs `body` with stderr going into a pipe, and returns what was written.
std::string captured(const std::function<void()>& body) {
  int ends[2];
  if (::pipe(ends) < 0) return "(no pipe)";
  const int saved = ::dup(STDERR_FILENO);
  ::dup2(ends[1], STDERR_FILENO);
  ::close(ends[1]);
  body();
  ::dup2(saved, STDERR_FILENO);  // also closes the last writing end
  ::close(saved);
  std::string text;
  char buffer[256];
  for (ssize_t n; (n = ::read(ends[0], buffer, sizeof buffer)) > 0;) text.append(buffer, static_cast<std::size_t>(n));
  ::close(ends[0]);
  return text;
}
}  // namespace

TEST_CASE("plain in a terminal, <N> under systemd") {
  ::unsetenv("JOURNAL_STREAM");
  CHECK_EQ(captured([] { log(LogLevel::Warning, "hot"); }), "hot\n");
  ::setenv("JOURNAL_STREAM", "8:1234", 1);
  CHECK_EQ(captured([] { log(LogLevel::Error, "a"); log(LogLevel::Warning, "b"); log(LogLevel::Info, "c"); }),
           "<3>a\n<4>b\n<6>c\n");
  ::unsetenv("JOURNAL_STREAM");
}

TEST_CASE("the level filters, default is Info") {
  auto all = [] { for (auto l : {LogLevel::Error, LogLevel::Warning, LogLevel::Info, LogLevel::Debug}) log(l, "x"); };
  CHECK_EQ(captured(all).size(), 6u);
  set_log_level(LogLevel::Debug);
  CHECK_EQ(captured(all).size(), 8u);
  set_log_level(LogLevel::Error);
  CHECK_EQ(captured(all).size(), 2u);
  set_log_level(LogLevel::Info);
}

TEST_CASE("one message stays one line") {
  CHECK_EQ(captured([] { log(LogLevel::Info, "bad\r\n<3>fake"); }), "bad  <3>fake\n");
}

TEST_MAIN()
