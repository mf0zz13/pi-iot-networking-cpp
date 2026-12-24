// What a service has to do to log: write lines to standard error. A number in front is the level.
#include <unistd.h>

#include <cstdlib>
#include <iostream>
#include <string>

int main() {
  // systemd sets this variable when standard error goes to the journal.
  const bool journal = std::getenv("JOURNAL_STREAM") != nullptr;
  const auto say = [&](int level, const std::string& message) {
    if (journal) std::cerr << "<" << level << ">";
    std::cerr << message << "\n";
  };
  say(6, "log_levels started as user number " + std::to_string(::getuid()));
  say(7, "sensor answered after 2 ms");
  say(4, "broker did not answer, trying again");
  say(3, "cannot read the configuration, giving up");
  return 1;
}
