// Runs the finished program lab_led_vault: one server, three visitors. It needs all TODOs.
#include <fcntl.h>

#include <vector>

#include "certs.hpp"
using testcerts::check;

namespace {

// A child process whose standard output and standard error we can read.
class Program {
 public:
  explicit Program(std::vector<std::string> words) {
    words.insert(words.begin(), std::string(LAB_BIN_DIR) + "/lab_led_vault");
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("pipe2");
    output_.reset(ends[0]);
    const nk::UniqueFd child_end(ends[1]);
    std::vector<char*> argv;
    for (std::string& word : words) argv.push_back(word.data());
    argv.push_back(nullptr);
    pid_ = ::fork();
    if (pid_ < 0) nk::throw_errno("fork");
    if (pid_ == 0) {
      ::prctl(PR_SET_PDEATHSIG, SIGKILL);   // a crashed test must not leave servers behind
      ::dup2(child_end.get(), STDOUT_FILENO);
      ::dup2(child_end.get(), STDERR_FILENO);
      ::execv(argv[0], argv.data());
      ::_exit(127);
    }
  }
  ~Program() {
    ::kill(pid_, SIGKILL);
    ::waitpid(pid_, nullptr, 0);
  }
  Program(const Program&) = delete;
  Program& operator=(const Program&) = delete;

  std::string line() {
    std::string text;
    char c = 0;
    while (::read(output_.get(), &c, 1) == 1 && c != '\n') text += c;
    return text;
  }
  // Skips other lines until one contains `part`. Empty: the program ended first.
  std::string line_with(const std::string& part) {
    while (true) {
      const std::string text = line();
      if (text.empty() || text.find(part) != std::string::npos) return text;
    }
  }
  std::string rest() {
    std::string text;
    char c = 0;
    while (::read(output_.get(), &c, 1) == 1) text += c;
    return text;
  }

 private:
  nk::UniqueFd output_;
  pid_t pid_ = -1;
};

}  // namespace

TEST_CASE("all TODOs: led_vault obeys a visitor it can identify, and nobody else") {
  Program server({"serve", testcerts::cert_dir(), "127.0.0.1", "0"});
  const std::string first = server.line();
  const std::string start = "Listening on 127.0.0.1:";
  check(first.starts_with(start), "led_vault did not start. It said: " + first);
  const std::string port = first.substr(start.size());

  // A visitor who does not speak TLS.
  {
    const nk::UniqueFd fd = nk::tcp_connect("127.0.0.1", static_cast<std::uint16_t>(std::stoi(port)));
    nk::send_all(fd.get(), nk::as_bytes("green on\n"));
    const std::string answer = server.line_with("refused");
    check(!answer.empty(), "a visitor without TLS was not refused");
  }

  // A visitor with a good certificate, after the bad one.
  Program visitor({"ask", testcerts::cert_dir(), "localhost", port, "green on", "red on"});
  CHECK_EQ(visitor.rest(), "Hello sentinel-01\nOK green on\nERR unknown command\n");
  check(!server.line_with("sentinel-01 left").empty(), "the server did not see the goodbye");
}

TEST_MAIN()
