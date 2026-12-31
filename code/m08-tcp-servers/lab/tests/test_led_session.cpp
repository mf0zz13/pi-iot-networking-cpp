// Tests for lab/…/led_session.hpp (TODO 5 and 6), without a server process.
#include "led_session.hpp"

#include <sys/socket.h>

#include <chrono>

#include "nk/tcp_server.hpp"
#include "nktest.hpp"
#include "watchdog.hpp"

using namespace std::chrono_literals;

TEST_CASE("TODO 5: led switches the right pin and says so") {
  nk::Bench bench = nk::open_bench();
  CHECK_EQ(run_command("led red on", bench), "OK red on");
  CHECK_EQ(run_command("led green on", bench), "OK green on");
  CHECK_EQ(run_command("led green off", bench), "OK green off");
  CHECK_EQ(run_command("  led   yellow  on ", bench), "OK yellow on");
  CHECK_EQ(bench.red->get(), true);
  CHECK_EQ(bench.yellow->get(), true);
  CHECK_EQ(bench.green->get(), false);
}

TEST_CASE("TODO 5: status shows all three LEDs as they are") {
  nk::Bench bench = nk::open_bench();
  CHECK_EQ(run_command("status", bench), "OK red=off yellow=off green=off");
  bench.yellow->set(true);   // not by a command
  CHECK_EQ(run_command("status", bench), "OK red=off yellow=on green=off");
}

struct FixedSensor : nk::Sensor {
  explicit FixedSensor(double v) : value(v) {}
  nk::Reading read() override { return {"temperature", value, "C", 0}; }
  double value;
};
struct BrokenSensor : nk::Sensor {
  nk::Reading read() override { throw std::system_error(ENXIO, std::generic_category(), "TMP102"); }
};

TEST_CASE("TODO 5: temp has one decimal, and a broken sensor gives an ERR") {
  nk::Bench bench = nk::open_bench();
  bench.temperature = std::make_unique<FixedSensor>(21.0);
  CHECK_EQ(run_command("temp", bench), "OK 21.0 C");
  bench.temperature = std::make_unique<FixedSensor>(-3.4375);
  CHECK_EQ(run_command("temp", bench), "OK -3.4 C");
  bench.temperature = std::make_unique<BrokenSensor>();
  CHECK_EQ(run_command("temp", bench), "ERR sensor failed");
}

TEST_CASE("TODO 5: mistakes get an ERR and change nothing") {
  nk::Bench bench = nk::open_bench();
  bench.red->set(true);
  CHECK_EQ(run_command("led blue on", bench), "ERR no such led");
  CHECK_EQ(run_command("led Red off", bench), "ERR no such led");
  CHECK_EQ(run_command("led blue maybe", bench), "ERR no such led");
  CHECK_EQ(run_command("led red maybe", bench), "ERR say on or off");
  for (const char* line : {"", "LED red off", "led red", "led red off now", "status please", "temp now", "quit now", "hello"}) {
    const std::string reply = run_command(line, bench);
    if (reply != "ERR unknown command") {
      throw nktest::Failure{"the line \"" + std::string(line) + "\" got \"" + reply + "\", expected \"ERR unknown command\""};
    }
  }
  CHECK_EQ(run_command("quit", bench), "OK bye");
  CHECK_EQ(run_command("status", bench), "OK red=on yellow=off green=off");
}

// The client says everything at once, then the server gets its turn, then we read the answers.
// Small texts fit in the kernel's buffers, so this needs neither threads nor a second process.
std::string conversation(const std::string& client_says) {
  const Watchdog watchdog("Does serve_client return when read_line() gives nullopt?");
  nk::Bench bench = nk::open_bench();
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const nk::UniqueFd client = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
  {
    const nk::Accepted server = nk::tcp_accept(listener.get());
    nk::send_all(client.get(), nk::as_bytes(client_says));
    ::shutdown(client.get(), SHUT_WR);   // "I have nothing more to say", but still listening
    serve_client(server.fd.get(), bench, 2s);
  }
  nk::set_io_timeout(client.get(), 5s);
  std::string answer;
  std::uint8_t buffer[256];
  try {
    while (const std::size_t count = nk::recv_some(client.get(), buffer)) {
      answer.append(buffer, buffer + count);
    }
  } catch (const std::system_error&) {
    answer += "(broken off)";   // the server left without reading everything, as after a quit
  }
  return answer;
}

TEST_CASE("TODO 6: every line gets exactly one reply line, in order") {
  CHECK_EQ(conversation("led red on\nstatus\r\n\nled red off\n"),
           "OK red on\nOK red=on yellow=off green=off\nERR unknown command\nOK red off\n");
}

TEST_CASE("TODO 6: quit is answered and ends the conversation") {
  CHECK_EQ(conversation("status\nquit\n"), "OK red=off yellow=off green=off\nOK bye\n");
  // Whatever follows quit is not read any more, so the kernel breaks the connection off.
  const std::string answer = conversation("quit\nstatus\n");
  if (answer != "OK bye\n" && answer != "OK bye\n(broken off)") {
    throw nktest::Failure{"the client sent quit and then status, and got\n" + answer +
                          "        After \"OK bye\", serve_client must return"};
  }
}

TEST_CASE("TODO 6: a half line at the end is not a command") {
  CHECK_EQ(conversation("led red on\nled red o"), "OK red on\n");
}

TEST_CASE("TODO 6: a silent client makes serve_client throw after the idle time") {
  const Watchdog watchdog("serve_client must let the timeout's exception pass through.");
  nk::Bench bench = nk::open_bench();
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const nk::UniqueFd client = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
  const nk::Accepted server = nk::tcp_accept(listener.get());
  nk::set_io_timeout(server.fd.get(), 3s);   // so that a missing timeout cannot hang this test
  const auto start = std::chrono::steady_clock::now();
  CHECK_THROWS(serve_client(server.fd.get(), bench, 100ms), std::system_error);
  if (std::chrono::steady_clock::now() - start > 2s) {
    throw nktest::Failure{"serve_client must call nk::set_io_timeout(fd, idle) before it reads"};
  }
}

TEST_CASE("TODO 6: 128 bytes may stand before the \\n. For one more, the ParseError passes through") {
  CHECK_EQ(conversation(std::string(128, 'a') + "\n"), "ERR unknown command\n");
  CHECK_THROWS(conversation(std::string(129, 'a') + "\n"), nk::ParseError);
  CHECK_EQ(conversation(std::string(127, 'a') + "\r\n"), "ERR unknown command\n");   // the \r counts
  CHECK_THROWS(conversation(std::string(128, 'a') + "\r\n"), nk::ParseError);
}

TEST_MAIN()
