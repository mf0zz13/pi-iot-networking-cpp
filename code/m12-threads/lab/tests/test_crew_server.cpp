// TODO 8 and 9: many clients, one breadboard. Talks to the finished lab_crew_server program.
#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "crew_session.hpp"
#include "nk/tcp.hpp"
#include "nktest.hpp"

using namespace std::chrono_literals;

// Starts the server on a free port and stops it at the end of the test.
class Server {
 public:
  explicit Server(const std::string& workers, const std::string& idle_seconds = "20") {
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("pipe2");
    output_.reset(ends[0]);
    nk::UniqueFd child_end(ends[1]);
    pid_ = ::fork();
    if (pid_ < 0) nk::throw_errno("fork");
    if (pid_ == 0) {
      ::prctl(PR_SET_PDEATHSIG, SIGKILL);   // a crashed test must not leave servers behind
      ::dup2(child_end.get(), STDOUT_FILENO);
      const std::string program = std::string(LAB_BIN_DIR) + "/lab_crew_server";
      ::execl(program.c_str(), "crew_server", "0", "127.0.0.1", workers.c_str(),
              idle_seconds.c_str(), nullptr);
      ::_exit(127);
    }
    child_end.reset();   // only the server may hold it, or we would not notice that it exited
    std::string line;
    char c = 0;
    while (::read(output_.get(), &c, 1) == 1 && c != '\n') line += c;
    const std::string start = "Listening on 127.0.0.1:";
    if (!line.starts_with(start)) {
      stop();
      throw nktest::Failure{"crew_server did not start (its error message is above). "
                            "Finish the queue and the pool first."};
    }
    port_ = static_cast<std::uint16_t>(std::stoi(line.substr(start.size())));
  }
  ~Server() { stop(); }
  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;

  std::uint16_t port() const { return port_; }

  // How many descriptors the server has open right now.
  std::size_t open_descriptors() const {
    std::size_t count = 0;
    for (int fd = 0; fd < 256; ++fd) {
      const std::string path = "/proc/" + std::to_string(pid_) + "/fd/" + std::to_string(fd);
      char target[8];
      if (::readlink(path.c_str(), target, sizeof target) >= 0) ++count;
    }
    return count;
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

class Client {
 public:
  explicit Client(const Server& server) : fd_(nk::tcp_connect("127.0.0.1", server.port())) {}
  explicit Client(nk::UniqueFd fd) : fd_(std::move(fd)) {}

  // Sends a command. The next reply line; "(closed)" or "(no answer)" if there is none.
  std::string ask(const std::string& command, std::chrono::milliseconds patience = 5s) {
    try {
      nk::send_all(fd_.get(), nk::as_bytes(command + "\n"));
      nk::set_io_timeout(fd_.get(), patience);
      std::string line;
      std::uint8_t byte = 0;
      while (true) {
        if (nk::recv_some(fd_.get(), std::span(&byte, 1)) == 0) return "(closed)";
        if (byte == '\n') return line;
        line += static_cast<char>(byte);
      }
    } catch (const std::system_error& problem) {
      return problem.code().value() == EAGAIN ? "(no answer)" : "(closed)";
    }
  }

 private:
  nk::UniqueFd fd_;
};

// Notices when two threads read it at the same time.
struct TouchySensor : nk::Sensor {
  std::atomic<int> inside = 0;
  std::atomic<bool> collision = false;
  nk::Reading read() override {
    if (++inside > 1) collision = true;
    std::this_thread::sleep_for(2ms);
    --inside;
    return {"temperature", 21.0, "C", 0};
  }
};

TEST_CASE("serve_client answers commands") {
  Desk desk(nk::open_bench());
  int ends[2];
  if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) < 0) nk::throw_errno("socketpair");
  nk::UniqueFd server_end(ends[1]);
  Client client{nk::UniqueFd(ends[0])};
  std::string problem;
  std::thread worker([&] {
    try {
      serve_client(server_end.get(), desk, 2s);
    } catch (const std::exception& e) {
      problem = e.what();
    }
    server_end.reset();
  });
  const std::string first = client.ask("led red on");
  const std::string second = client.ask("led blue on");
  { const Client gone = std::move(client); }
  worker.join();
  if (!problem.empty()) throw nktest::Failure{"serve_client threw: " + problem};
  CHECK_EQ(first, "OK red on");
  CHECK_EQ(second, "ERR no such led");
}

TEST_CASE("two workers never use the breadboard at the same time") {
  Desk desk(nk::open_bench());
  auto touchy = std::make_unique<TouchySensor>();
  TouchySensor& sensor = *touchy;
  desk.bench.temperature = std::move(touchy);
  std::atomic<int> good_answers = 0;
  {
    std::vector<std::jthread> threads;
    for (int i = 0; i < 4; ++i) {
      threads.emplace_back([&] {
        int ends[2];
        if (::socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, ends) < 0) return;
        Client client{nk::UniqueFd(ends[0])};
        std::jthread worker([&desk, end = ends[1]] {
          const nk::UniqueFd owner(end);
          try {
            serve_client(owner.get(), desk, 5s);
          } catch (const std::exception&) {   // shows up as a missing answer
          }
        });
        for (int n = 0; n < 10; ++n) {
          if (client.ask("temp") == "OK 21.0 C") ++good_answers;
        }
        const Client gone = std::move(client);   // hangs up, so the worker can finish
      });
    }
  }
  if (sensor.collision) {
    throw nktest::Failure{"two threads read the sensor at the same time: hold desk.mutex while "
                          "run_command() runs"};
  }
  CHECK_EQ(good_answers.load(), 40);
}

TEST_CASE("a silent client does not block the others") {
  const Server server("4");
  const Client silent1(server), silent2(server), silent3(server);
  Client polite(server);
  // "(no answer)": does a worker hold desk.mutex while it waits for its client?
  CHECK_EQ(polite.ask("led green on"), "OK green on");
  Client late(server);   // all four workers are taken now
  CHECK_EQ(late.ask("temp", 300ms), "(no answer)");
}

TEST_CASE("waiting clients get their turn when a worker is free") {
  const Server server("1");
  auto first = std::make_unique<Client>(server);
  CHECK_EQ(first->ask("led red on"), "OK red on");
  Client second(server);
  CHECK_EQ(second.ask("led red off", 200ms), "(no answer)");
  first.reset();
  CHECK_EQ(second.ask("led yellow on"), "OK red off");   // the answer to the first question
}

TEST_CASE("the server closes every finished connection") {
  const Server server("2");
  {
    Client warm_up(server);
    CHECK_EQ(warm_up.ask("led red off"), "OK red off");
  }
  for (int i = 0; i < 30; ++i) {
    Client client(server);
    CHECK_EQ(client.ask("led green on"), "OK green on");
  }
  // The last connections are closed a moment after the client hangs up.
  std::size_t open = 0;
  for (int tries = 0; tries < 100 && (open = server.open_descriptors()) > 15; ++tries) {
    std::this_thread::sleep_for(20ms);
  }
  if (open > 15) {
    throw nktest::Failure{"after 31 clients have left, the server still has " +
                          std::to_string(open) + " descriptors open: who closes the client's fd?"};
  }
}

TEST_MAIN()
