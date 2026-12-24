// Starts the finished responder program and asks it questions, over the loopback interface.
#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <string>

#include "discovery.hpp"
#include "nk/udp.hpp"
#include "watchdog.hpp"

using namespace std::chrono_literals;

class Responder {
 public:
  Responder() {
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("pipe2");
    output_.reset(ends[0]);
    nk::UniqueFd child_end(ends[1]);
    pid_ = ::fork();
    if (pid_ < 0) nk::throw_errno("fork");
    if (pid_ == 0) {
      ::prctl(PR_SET_PDEATHSIG, SIGKILL);   // a crashed test must not leave programs behind
      ::dup2(child_end.get(), STDOUT_FILENO);
      const std::string program = std::string(LAB_BIN_DIR) + "/lab_responder";
      ::execl(program.c_str(), "lab_responder", "robot", "7009", "127.0.0.1", "0", nullptr);
      ::_exit(127);
    }
    // Only the responder may hold the writing end now, or we would never notice that it ended.
    child_end.reset();
    std::string line;
    char c = 0;
    while (::read(output_.get(), &c, 1) == 1 && c != '\n') line += c;
    const std::string start = "robot answers on port ";
    if (!line.starts_with(start)) {
      stop();
      throw nktest::Failure{"lab_responder did not start (its error message is above). "
                            "Finish TODO 1 to 7 first"};
    }
    port_ = static_cast<std::uint16_t>(std::stoi(line.substr(start.size())));
  }
  ~Responder() { stop(); }
  Responder(const Responder&) = delete;
  Responder& operator=(const Responder&) = delete;

  nk::SocketAddress at(const std::string& address) const {
    return nk::resolve(address, port_, SOCK_DGRAM).front();
  }

 private:
  void stop() {
    if (pid_ > 0) {
      ::kill(pid_, SIGKILL);
      ::waitpid(pid_, nullptr, 0);
    }
    pid_ = -1;
  }
  nk::UniqueFd output_;
  pid_t pid_ = -1;
  std::uint16_t port_ = 0;
};

static void expect_robot(const std::vector<FoundDevice>& found) {
  CHECK_EQ(found.size(), std::size_t{1});
  CHECK_EQ(found[0].name, "robot");
  CHECK_EQ(found[0].service.to_string(), "127.0.0.1:7009");
}

TEST_CASE("the responder survives rubbish and is found by its address") {
  const Responder robot;
  const nk::UniqueFd fd = nk::udp_socket();
  nk::udp_send(fd.get(), robot.at("127.0.0.1"), nk::as_bytes("rubbish"));
  nk::udp_send(fd.get(), robot.at("127.0.0.1"), nk::as_bytes(""));
  expect_robot(find_devices(fd.get(), robot.at("127.0.0.1"), 42, 3, 300ms));
}

TEST_CASE("the responder is found through the group, without knowing its address") {
  const Responder robot;
  const nk::UniqueFd fd = nk::udp_socket();
  nk::join_multicast(fd.get(), discovery_group, "127.0.0.1");
  expect_robot(find_devices(fd.get(), robot.at(discovery_group), 43, 3, 300ms));
}

int main() { return run_with_time_limit(25); }
