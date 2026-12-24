// Runs the finished program lab_bench_api and talks to it as a client would. It needs all TODOs.
#include <fcntl.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <string>
#include <vector>

#include "nk/tcp.hpp"
#include "nktest.hpp"

using namespace std::chrono_literals;

// Starts the server on a free port and stops it at the end of the test.
class Server {
 public:
  Server() {
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("pipe2");
    output_.reset(ends[0]);
    nk::UniqueFd child_end(ends[1]);
    pid_ = ::fork();
    if (pid_ < 0) nk::throw_errno("fork");
    if (pid_ == 0) {
      ::prctl(PR_SET_PDEATHSIG, SIGKILL);   // a crashed test must not leave servers behind
      ::dup2(child_end.get(), STDOUT_FILENO);
      const std::string program = std::string(LAB_BIN_DIR) + "/lab_bench_api";
      ::execl(program.c_str(), "bench_api", "127.0.0.1", "0", "3\" shelf", nullptr);
      ::_exit(127);
    }
    child_end.reset();
    std::string line;
    char c = 0;
    while (::read(output_.get(), &c, 1) == 1 && c != '\n') line += c;
    const std::string start = "Listening on 127.0.0.1:";
    if (!line.starts_with(start)) throw nktest::Failure{"bench_api did not start"};
    port_ = static_cast<std::uint16_t>(std::stoi(line.substr(start.size())));
  }
  ~Server() {
    ::kill(pid_, SIGKILL);
    ::waitpid(pid_, nullptr, 0);
  }
  Server(const Server&) = delete;
  Server& operator=(const Server&) = delete;

  // Sends the pieces with a short pause between them, and returns everything until the server
  // closes the connection.
  std::string talk(const std::vector<std::string>& pieces) const {
    const nk::UniqueFd fd = nk::tcp_connect("127.0.0.1", port_);
    nk::set_io_timeout(fd.get(), 5s);
    std::string answer;
    std::uint8_t buffer[1024];
    try {
      for (const std::string& piece : pieces) {
        nk::send_all(fd.get(), nk::as_bytes(piece));
        ::usleep(20'000);
      }
      while (const std::size_t count = nk::recv_some(fd.get(), buffer)) {
        answer += nk::to_text(nk::ByteView(buffer, count));
      }
    } catch (const std::system_error& e) {
      throw nktest::Failure{std::string("the server did not answer and close (") + e.what() +
                            "). Do test_http and test_json pass? They tell you more."};
    }
    return answer;
  }

 private:
  nk::UniqueFd output_;
  pid_t pid_ = -1;
  std::uint16_t port_ = 0;
};

static void expect_contains(const std::string& text, const std::string& part) {
  if (text.find(part) == std::string::npos) {
    throw nktest::Failure{"the answer should contain " + part + ", but it was:\n" + text};
  }
}

TEST_CASE("bench_api: switch an LED and read the status over ONE connection, in odd pieces") {
  const Server server;
  const std::string answer = server.talk({
      "PUT /api/leds/red HTTP/1.1\r\nHost: pi\r\nContent-Le",
      "ngth: 11\r\n\r\n{\"on\":",
      "true}GET /api/status HTTP/1.1\r\nHost: pi\r\nConnection: close\r\n\r\n",
  });
  expect_contains(answer, "HTTP/1.1 200 OK\r\n");
  expect_contains(answer, "{\"led\":\"red\",\"on\":true}\n");
  expect_contains(answer, "\"name\":\"3\\\" shelf\",\"red\":true,\"yellow\":false,\"green\":false,\"temperature\":");
}

TEST_CASE("bench_api: mistakes get the right status code, and the server lives on") {
  const Server server;
  const auto put = [&](const std::string& target, const std::string& body) {
    return server.talk({"PUT " + target + " HTTP/1.1\r\nConnection: close\r\nContent-Length: " +
                        std::to_string(body.size()) + "\r\n\r\n" + body});
  };
  expect_contains(put("/api/leds/blue", "{\"on\":true}"), "HTTP/1.1 404 Not Found\r\n");
  expect_contains(put("/api/leds/red", "{\"on\":\"maybe\"}"), "HTTP/1.1 400 Bad Request\r\n");
  expect_contains(put("/api/leds/red", "{\"on\":true"), "HTTP/1.1 400 Bad Request\r\n");
  expect_contains(put("/api/status", ""), "\r\nAllow: GET\r\n");
  expect_contains(server.talk({"nonsense\r\n\r\n"}), "HTTP/1.1 400 Bad Request\r\n");
  expect_contains(put("/api/leds/green", "{\"on\":true}"), "HTTP/1.1 200 OK\r\n");
}

TEST_MAIN()
