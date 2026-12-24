// Helpers for the tests that need a broker or certificates: start a tool, clean up afterwards.
#pragma once
#include <fcntl.h>
#include <poll.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

namespace nktest {

inline std::filesystem::path tool(const std::string& name) {
  const auto here = std::filesystem::absolute(__FILE__).parent_path();
  return (here / ".." / ".." / ".." / "tools" / name).lexically_normal();
}

// A new empty directory that disappears at the end of the scope.
class TempDir {
 public:
  TempDir() {
    std::string name = (std::filesystem::temp_directory_path() / "nktest-XXXXXX").string();
    if (!::mkdtemp(name.data())) nk::throw_errno("mkdtemp");
    path_ = name;
  }
  ~TempDir() {
    std::error_code ignored;
    std::filesystem::remove_all(path_, ignored);
  }
  TempDir(const TempDir&) = delete;
  TempDir& operator=(const TempDir&) = delete;
  std::string file(const std::string& name) const { return (path_ / name).string(); }
  std::string str() const { return path_.string(); }

 private:
  std::filesystem::path path_;
};

// A running child process. Its standard output can be read line by line.
class Process {
 public:
  explicit Process(std::vector<std::string> command) {
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("pipe2");
    output_.reset(ends[0]);
    const nk::UniqueFd child_end(ends[1]);
    std::vector<char*> argv;
    for (auto& word : command) argv.push_back(word.data());
    argv.push_back(nullptr);
    pid_ = ::fork();
    if (pid_ < 0) nk::throw_errno("fork");
    if (pid_ == 0) {
      ::prctl(PR_SET_PDEATHSIG, SIGKILL);   // a crashed test must not leave brokers behind
      ::dup2(child_end.get(), STDOUT_FILENO);
      ::execvp(argv[0], argv.data());
      ::_exit(127);
    }
  }
  ~Process() {
    signal(SIGCONT);
    signal(SIGKILL);
    if (pid_ > 0) ::waitpid(pid_, nullptr, 0);
  }
  Process(const Process&) = delete;
  Process& operator=(const Process&) = delete;

  void signal(int number) {
    if (pid_ > 0) ::kill(pid_, number);
  }
  // Gives up after 10 seconds of silence and returns what it has.
  std::string read_line() {
    std::string line;
    char c = 0;
    pollfd waiter{output_.get(), POLLIN, 0};
    while (::poll(&waiter, 1, 10'000) > 0 && ::read(output_.get(), &c, 1) == 1 && c != '\n') line += c;
    return line;
  }
  int wait() {   // the exit code
    int status = 0;
    ::waitpid(pid_, &status, 0);
    pid_ = -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
  }

 private:
  nk::UniqueFd output_;
  pid_t pid_ = -1;
};

// The course's test broker on a free port.
class MiniBroker {
 public:
  explicit MiniBroker(std::vector<std::string> options = {})
      : process_(command(std::move(options))) {
    const std::string line = process_.read_line();
    if (!line.starts_with("PORT ")) throw std::runtime_error("mini_broker.py did not start");
    port_ = static_cast<std::uint16_t>(std::stoi(line.substr(5)));
  }
  std::uint16_t port() const { return port_; }
  void signal(int number) { process_.signal(number); }

 private:
  static std::vector<std::string> command(std::vector<std::string> options) {
    std::vector<std::string> all{"python3", tool("mini_broker.py").string(), "--port", "0"};
    all.insert(all.end(), options.begin(), options.end());
    return all;
  }
  Process process_;
  std::uint16_t port_ = 0;
};

inline void make_test_certs(const TempDir& dir) {
  Process script({"bash", tool("make_test_certs.sh").string(), dir.str()});
  if (script.wait() != 0) throw std::runtime_error("make_test_certs.sh failed");
}

}  // namespace nktest
