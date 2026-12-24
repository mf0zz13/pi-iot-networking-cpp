// The bench crew: four threads share one breadboard and never touch the same thing unguarded.
//   bench_crew [port] [bind-address] [seconds]
// Default: 5120 127.0.0.1 0, and 0 seconds means: run until the button is pressed.
//   sensor thread    reads the temperature once a second
//   LED thread       shows how far it has risen: green, yellow, red
//   network thread   tells it to anyone who connects
//   main thread      waits for the button, then sends the others home
#include <poll.h>

#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>

#include "nk/bench.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;

// The noticeboard in the middle: the latest temperature, and whether it is time to go home.
// It is the only object that several threads use.
class Board {
 public:
  void post(double celsius) {
    std::lock_guard lock(mutex_);
    celsius_ = celsius;
    ++version_;
    changed_.notify_all();
  }

  // The latest value, or nullopt before the first one.
  std::optional<double> latest() const {
    std::lock_guard lock(mutex_);
    return celsius_;
  }

  // Sleeps until there is a value newer than number `seen`. nullopt = time to stop.
  std::optional<double> wait_newer(int& seen) {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [&] { return stopping_ || version_ != seen; });
    if (stopping_) return std::nullopt;
    seen = version_;
    return celsius_;
  }

  // Sleeps for `time`, but wakes up early when it is time to stop. Then it returns false.
  bool pause(std::chrono::milliseconds time) {
    std::unique_lock lock(mutex_);
    changed_.wait_for(lock, time, [this] { return stopping_; });
    return !stopping_;
  }

  void stop() {
    std::lock_guard lock(mutex_);
    stopping_ = true;
    changed_.notify_all();
  }

  bool stopping() const {
    std::lock_guard lock(mutex_);
    return stopping_;
  }

 private:
  mutable std::mutex mutex_;         // guards the three members below
  std::optional<double> celsius_;
  int version_ = 0;                  // how many values have been posted
  bool stopping_ = false;
  std::condition_variable changed_;  // "something above is different now"
};

// Only this thread uses the sensor.
void run_sensor(nk::Sensor& sensor, Board& board) {
  do {
    try {
      board.post(sensor.read().value);
    } catch (const std::exception& problem) {   // a loose wire must not end the program
      std::cerr << "sensor: " + std::string(problem.what()) + "\n";
    }
  } while (board.pause(1s));
}

// Only this thread uses the LEDs. It compares with the first reading, so that a room sensor
// and the much hotter CPU sensor both start at green.
void run_leds(nk::Bench& bench, Board& board) {
  int seen = 0;
  std::optional<double> first;
  while (const std::optional<double> now = board.wait_newer(seen)) {
    if (!first) first = now;
    const double rise = *now - *first;
    bench.green->set(rise < 0.5);
    bench.yellow->set(rise >= 0.5 && rise < 1.5);
    bench.red->set(rise >= 1.5);
  }
  bench.green->set(false);
  bench.yellow->set(false);
  bench.red->set(false);
}

std::string answer(const Board& board) {
  const std::optional<double> celsius = board.latest();
  if (!celsius) return "no reading yet\n";
  std::ostringstream text;
  text << std::fixed << std::setprecision(2) << *celsius << " C\n";
  return text.str();
}

void serve_client(int fd, const Board& board) {
  nk::set_io_timeout(fd, 5s);
  nk::send_all(fd, nk::as_bytes("Press Enter for the latest temperature.\n"));
  std::array<std::uint8_t, 64> buffer;
  while (nk::recv_some(fd, buffer) > 0) nk::send_all(fd, nk::as_bytes(answer(board)));
}

// Only this thread uses the listener.
void run_network(int listener, const Board& board) {
  while (!board.stopping()) {
    pollfd waiter{listener, POLLIN, 0};
    if (::poll(&waiter, 1, 200) <= 0) continue;   // nobody came: look at the board again
    try {
      const nk::Accepted client = nk::tcp_accept(listener);
      std::cout << client.peer.to_string() + " connected\n" << std::flush;
      serve_client(client.fd.get(), board);
    } catch (const std::exception& problem) {
      std::cout << "client dropped: " + std::string(problem.what()) + "\n" << std::flush;
    }
  }
}

// Returns when the button goes down, or when `seconds` are over (0 = no limit).
void wait_for_button(nk::InputPin& button, int seconds) {
  pollfd waiter{button.fd(), POLLIN, 0};
  while (::poll(&waiter, 1, seconds > 0 ? seconds * 1000 : -1) > 0) {
    const std::optional<nk::EdgeEvent> event = button.read_event();
    if (event && event->pressed) return;
  }
}

// Stops the crew when it is destroyed, also if an exception ends main's work early.
struct StopAtEnd {
  Board& board;
  ~StopAtEnd() { board.stop(); }
};

int main(int argc, char** argv) {
  try {
    const auto port = static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 5120);
    const std::string address = argc > 2 ? argv[2] : "127.0.0.1";
    const int seconds = argc > 3 ? std::stoi(argv[3]) : 0;

    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd listener = nk::tcp_listen(port, address);
    Board board;
    std::jthread sensor([&] { run_sensor(*bench.temperature, board); });
    std::jthread leds([&] { run_leds(bench, board); });
    std::jthread network([&] { run_network(listener.get(), board); });
    const StopAtEnd stopper{board};   // declared last, so destroyed first: stop, then wait
    std::cout << "crew at work on " + address + ":" + std::to_string(port) + "\n" << std::flush;

    wait_for_button(*bench.button, seconds);
    std::cout << "going home\n" << std::flush;
  } catch (const std::exception& problem) {
    std::cerr << "bench_crew: " << problem.what() << "\n";
    return 1;
  }
  std::cout << "all threads have finished\n";
}
