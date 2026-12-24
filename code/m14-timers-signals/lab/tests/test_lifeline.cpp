// All four headers at work: runs lab_lifeline, the node, against a hub that behaves badly.
#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>

#include <array>
#include <optional>

#include "helpers.hpp"
#include "nk/framing.hpp"
#include "nk/tcp.hpp"

// The running node. Its standard output arrives here line by line.
class Node {
 public:
  explicit Node(std::uint16_t port) {
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("test: pipe2");
    output_.reset(ends[0]);
    const nk::UniqueFd child_end(ends[1]);
    const std::string number = std::to_string(port);
    pid_ = ::fork();   // a copy of this process, which then becomes lab_lifeline
    if (pid_ < 0) nk::throw_errno("test: fork");
    if (pid_ == 0) {
      ::prctl(PR_SET_PDEATHSIG, SIGKILL);
      ::dup2(child_end.get(), STDOUT_FILENO);
      ::dup2(child_end.get(), STDERR_FILENO);
      ::execl(LAB_BIN_DIR "/lab_lifeline", "lab_lifeline", "127.0.0.1", number.c_str(), "50", "200", nullptr);
      ::_exit(127);
    }
  }
  ~Node() {
    if (pid_ > 0) {
      ::kill(pid_, SIGKILL);
      ::waitpid(pid_, nullptr, 0);
    }
  }
  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;

  // Waits for the node's next visit. Notices when the node has ended instead.
  nk::UniqueFd visit(const nk::UniqueFd& listener) {
    const auto give_up = Clock::now() + 20s;
    while (!readable(listener.get(), 50ms)) {
      pollfd ended{output_.get(), 0, 0};   // POLLHUP is reported without asking for it
      if (::poll(&ended, 1, 0) > 0) expect("(a visit)");   // fails, and shows what the node said
      require(Clock::now() < give_up, "the node did not connect within 20 seconds");
    }
    nk::UniqueFd fd = nk::tcp_accept(listener.get()).fd;
    nk::set_io_timeout(fd.get(), 20s);
    return fd;
  }

  // Reads until a line contains `text`.
  void expect(const std::string& text) {
    std::string seen;
    while (true) {
      std::string line;
      char c = 0;
      while (true) {
        require(readable(output_.get(), 20s), "waited 20 seconds for \"" + text + "\". The node said:\n" + seen);
        if (::read(output_.get(), &c, 1) != 1) throw nktest::Failure{"the node ended before it said \"" + text + "\". It said:\n" + seen};
        if (c == '\n') break;
        line += c;
      }
      if (line.find(text) != std::string::npos) return;
      seen += "          " + line + "\n";
    }
  }
  int stop(int signal) {
    ::kill(pid_, signal);
    int status = 0;
    ::waitpid(pid_, &status, 0);
    pid_ = -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
  }

 private:
  nk::UniqueFd output_;
  pid_t pid_ = -1;
};

static void answer_one_ping(int fd) {
  nk::FrameDecoder decoder;
  std::array<std::uint8_t, 256> buffer;
  while (true) {
    const std::size_t count = nk::recv_some(fd, buffer);
    require(count > 0, "the node hung up instead of sending a Ping");
    decoder.feed(nk::ByteView(buffer).first(count));
    if (const auto frame = decoder.next()) {
      require(frame->type == nk::MsgType::Ping, "expected a Ping from the node");
      return nk::send_all(fd, nk::encode_frame({nk::MsgType::Pong, {}}));
    }
  }
}

TEST_CASE("lifeline: online, hub gone, hub back, and a clean end") {
  nk::UniqueFd listener = nk::tcp_listen(0);
  const std::uint16_t port = nk::local_port(listener.get());
  Node node(port);

  {
    const nk::UniqueFd fd = node.visit(listener);
    answer_one_ping(fd.get());
    node.expect("online");
    listener.reset();   // the hub dies: nobody listens any more, and the connection ends
  }
  ClosedPort closed("127.0.0.1", port);   // keeps the number for us while the hub is away
  node.expect("connection lost");
  node.expect("Connection refused");   // the node knocks, and nobody is there
  node.expect("failure 3");

  listener = closed.open();   // the hub is back on the same port
  const nk::UniqueFd fd = node.visit(listener);
  answer_one_ping(fd.get());
  node.expect("online");

  CHECK_EQ(node.stop(SIGTERM), 0);
}

TEST_CASE("lifeline: a hub that accepts and then says nothing is given up") {
  const nk::UniqueFd listener = nk::tcp_listen(0);
  Node node(nk::local_port(listener.get()));
  const nk::UniqueFd fd = node.visit(listener);
  node.expect("the hub is silent");
  node.expect("failure 1");
  const nk::UniqueFd again = node.visit(listener);   // it tries again, and nobody restarted it
  CHECK_EQ(node.stop(SIGINT), 0);
}

int main() {
  const Watchdog watchdog("The node and the test wait for each other.");
  return nktest::run_all();
}
