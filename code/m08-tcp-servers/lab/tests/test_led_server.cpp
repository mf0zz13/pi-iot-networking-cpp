// Tests the finished led_server program over loopback (TODO 7, and everything it needs).
#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <optional>
#include <string>

#include "nk/tcp.hpp"
#include "nktest.hpp"

using namespace std::chrono_literals;

// Starts the server on a free port and stops it at the end of the test.
class Server {
 public:
  explicit Server(const std::string& idle_seconds = "20") {
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("pipe2");
    output_.reset(ends[0]);
    nk::UniqueFd child_end(ends[1]);
    pid_ = ::fork();
    if (pid_ < 0) nk::throw_errno("fork");
    if (pid_ == 0) {
      ::prctl(PR_SET_PDEATHSIG, SIGKILL);   // a crashed test must not leave servers behind
      ::dup2(child_end.get(), STDOUT_FILENO);
      const std::string program = std::string(LAB_BIN_DIR) + "/lab_led_server";
      ::execl(program.c_str(), "led_server", "0", "127.0.0.1", idle_seconds.c_str(), nullptr);
      ::_exit(127);
    }
    // Only the server may hold the writing end now, or we would never notice that it exited.
    child_end.reset();
    std::string line;
    char c = 0;
    while (::read(output_.get(), &c, 1) == 1 && c != '\n') line += c;
    const std::string start = "Listening on 127.0.0.1:";
    if (!line.starts_with(start)) {
      stop();
      throw nktest::Failure{"led_server did not start (its error message is above). "
                            "Finish TODO 1 to 4 first."};
    }
    port_ = static_cast<std::uint16_t>(std::stoi(line.substr(start.size())));
  }
  ~Server() { stop(); }
  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;

  std::uint16_t port() const { return port_; }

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

class Client {
 public:
  explicit Client(const Server& server) : fd_(nk::tcp_connect("127.0.0.1", server.port())) {}

  void say(const std::string& text) { nk::send_all(fd_.get(), nk::as_bytes(text)); }

  // The next reply line; "(closed)" or "(no answer)" if there is none.
  std::string hear(std::chrono::milliseconds patience = 8s) {
    nk::set_io_timeout(fd_.get(), patience);
    std::string line;
    std::uint8_t byte = 0;
    try {
      while (true) {
        if (nk::recv_some(fd_.get(), std::span(&byte, 1)) == 0) return "(closed)";
        if (byte == '\n') return line;
        line += static_cast<char>(byte);
      }
    } catch (const std::system_error& e) {
      return e.code().value() == EAGAIN ? "(no answer)" : "(closed)";
    }
  }
  std::string ask(const std::string& command) {
    say(command + "\n");
    return hear();
  }
  // Breaks the connection the rude way: the server's next read or write fails.
  void slam_the_door() {
    const linger now{1, 0};
    ::setsockopt(fd_.get(), SOL_SOCKET, SO_LINGER, &now, sizeof now);
    fd_.reset();
  }

 private:
  nk::UniqueFd fd_;
};

TEST_CASE("a client can switch LEDs, and the next client sees the result") {
  const Server server;
  {
    Client first(server);
    CHECK_EQ(first.ask("led green on"), "OK green on");
    CHECK_EQ(first.ask("quit"), "OK bye");
    CHECK_EQ(first.hear(), "(closed)");
  }
  Client second(server);
  CHECK_EQ(second.ask("status"), "OK red=off yellow=off green=on");
}

TEST_CASE("one command in two pieces, two commands in one piece") {
  const Server server;
  Client client(server);
  client.say("led r");
  ::usleep(50'000);
  client.say("ed on\nstatus\nquit\n");
  CHECK_EQ(client.hear(), "OK red on");
  CHECK_EQ(client.hear(), "OK red=on yellow=off green=off");
  CHECK_EQ(client.hear(), "OK bye");
}

TEST_CASE("the server survives bad clients") {
  const Server server;
  Client rude(server);
  CHECK_EQ(rude.ask("status"), "OK red=off yellow=off green=off");
  rude.slam_the_door();
  Client endless(server);
  endless.say(std::string(300, 'a'));
  CHECK_EQ(endless.hear(), "(closed)");
  Client polite(server);
  // "(closed)" here means the server died: does serve_forever catch exceptions per client?
  CHECK_EQ(polite.ask("status"), "OK red=off yellow=off green=off");
}

TEST_CASE("a silent client is dropped, and then the next one gets its turn") {
  const Server server("1");
  Client silent(server);
  Client waiting(server);
  CHECK_EQ(waiting.ask("status"), "OK red=off yellow=off green=off");
  CHECK_EQ(silent.hear(), "(closed)");
}

TEST_CASE("one at a time: the second client waits until the first has finished") {
  const Server server;
  Client first(server);
  CHECK_EQ(first.ask("status"), "OK red=off yellow=off green=off");
  Client second(server);       // connects at once: the kernel put it in the queue
  second.say("status\n");
  CHECK_EQ(second.hear(300ms), "(no answer)");
  CHECK_EQ(first.ask("quit"), "OK bye");
  CHECK_EQ(second.hear(), "OK red=off yellow=off green=off");
}

TEST_MAIN()
