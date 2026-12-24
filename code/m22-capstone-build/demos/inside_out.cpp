// A part reports a problem to its owner, and the owner destroys the part, while the part's own
// function is still running. Every piece is fine on its own. Together they are a bug.
//   inside_out now         the owner destroys it at once: compile with -fsanitize=address
//   inside_out later       the part only makes a note, and the loop reports it on its next turn
#include <sys/epoll.h>

#include <chrono>
#include <functional>
#include <iostream>
#include <memory>
#include <string>

#include "nk/event_loop.hpp"
#include "nk/timer.hpp"

class Line {
 public:
  Line(nk::EventLoop& loop, std::function<void(const std::string&)> lost, bool later)
      : loop_(loop), lost_(std::move(lost)), later_(later) {
    loop_.add(report_.fd(), EPOLLIN, [this](std::uint32_t) {
      report_.acknowledge();
      const auto lost = lost_;                 // it may destroy us, and lost_ with us
      lost(reason_);
    });
  }
  ~Line() { loop_.remove(report_.fd()); }

  // Handles three packets. The second one is damaged.
  void receive() {
    for (int packet = 1; packet <= 3; ++packet) {
      if (packet == 2) fail("packet 2 is damaged");
      if (broken_) return;                     // with "now", this line reads memory that is gone
      ++handled_;
      std::cout << "handled packet " << packet << std::endl;
    }
  }

 private:
  void fail(const std::string& reason) {
    broken_ = true;
    reason_ = reason;
    if (later_) report_.arm(std::chrono::milliseconds(0));
    else lost_(reason);
  }

  nk::EventLoop& loop_;
  std::function<void(const std::string&)> lost_;
  nk::TimerFd report_;
  std::string reason_;
  bool later_;
  bool broken_ = false;
  int handled_ = 0;
};

int main(int argc, char** argv) {
  const bool later = argc > 1 && std::string(argv[1]) == "later";
  nk::EventLoop loop;
  std::unique_ptr<Line> line;
  line = std::make_unique<Line>(loop, [&](const std::string& reason) {
    std::cout << "owner: " << reason << ", I drop the line" << std::endl;
    line.reset();
  }, later);
  line->receive();
  if (line) loop.run_once(std::chrono::seconds(1));
  std::cout << (line ? "the line is still there" : "the line is gone") << std::endl;
}
