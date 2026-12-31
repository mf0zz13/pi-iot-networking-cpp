// Ends a test program when one of its tests hangs, and says why. After a failed run it also says
// what is still open.
#pragma once
#include <signal.h>
#include <unistd.h>

#include <cctype>
#include <exception>
#include <iostream>
#include <set>
#include <string>
#include <utility>

#include <nktest.hpp>

// The numbers in front of the colon: "TODO 2 and 3: ..." gives 2 and 3, any other text gives none.
inline std::set<int> todo_numbers(const std::string& text) {
  std::set<int> numbers;
  if (!text.starts_with("TODO ")) return numbers;
  for (const char c : text.substr(0, text.find(':'))) {
    if (std::isdigit(static_cast<unsigned char>(c))) numbers.insert(c - '0');
  }
  return numbers;
}

// A test has failed. A TODO that is not written yet throws its own number, and that says more
// than the name of a test for two TODOs. 0 stands for a test of the whole lab.
inline void note_open(std::set<int>& open, const std::string& test, const std::string& reason) {
  const std::set<int> tested = todo_numbers(test);
  const std::set<int> unwritten = todo_numbers(reason);
  if (tested.empty()) open.insert(0);
  open.insert(unwritten.begin(), unwritten.end());
  if (unwritten.empty() || tested.size() == 1) open.insert(tested.begin(), tested.end());
}

inline void show_open(const std::set<int>& open, const char* file, int first, int last) {
  std::string list;
  for (const int todo : open) {
    if (todo >= first && todo <= last) list += (list.empty() ? "" : ", ") + std::to_string(todo);
  }
  if (!list.empty()) std::cout << "  " << file << ": TODO " << list << "\n";
}

// `seconds` is the limit for each test, not for all of them together.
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

  static std::set<int> open;
  for (auto& [name, body] : nktest::cases()) {
    body = [name = name, body = std::move(body), seconds] {
      ::alarm(seconds);   // starts the time again
      try {
        body();
      } catch (const nktest::Failure&) {
        note_open(open, name, "");
        throw;
      } catch (const std::exception& problem) {
        note_open(open, name, problem.what());
        throw;
      }
    };
  }
  const int result = nktest::run_all();
  if (result != 0) {
    std::cout << "Not passed yet in this test program:\n";
    if (open.contains(0)) {
      std::cout << "  it runs the whole lab, both files. test_udp and test_discovery name the open TODOs.\n";
    } else {
      show_open(open, "lab/starter/include/nk/udp.hpp", 1, 4);
      show_open(open, "lab/starter/discovery.hpp", 5, 8);
    }
    std::cout << "The lab is finished when test_udp, test_discovery and test_responder all pass.\n";
  }
  return result;
}
