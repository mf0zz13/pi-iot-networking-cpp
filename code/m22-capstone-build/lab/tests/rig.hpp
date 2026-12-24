// Shared by the tests of module 22: they start the real program, lab_sentinel, on a simulated bench,
// and watch it from the outside: its log, its LEDs, the broker, the network.
#pragma once
#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include <nktest.hpp>

#include "nk/bytes.hpp"
#include "nk/connect.hpp"
#include "nk/error.hpp"
#include "nk/json.hpp"
#include "nk/mqtt.hpp"
#include "nk/sensor.hpp"
#include "nk/stream.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;

namespace rig {

using Clock = std::chrono::steady_clock;

// Generous, because a busy Pi is slow. A program that works never waits this long.
constexpr auto kPatience = 20s;

// Like CHECK, but with an explanation in plain words.
inline void require(bool condition, const std::string& otherwise) {
  if (!condition) throw nktest::Failure{otherwise};
}

inline bool readable(int fd, std::chrono::milliseconds timeout) {
  return nk::detail::wait_ready(fd, POLLIN, Clock::now() + timeout);
}

// A new empty directory that disappears at the end of the scope.
class TempDir {
 public:
  TempDir() {
    std::string name = (std::filesystem::temp_directory_path() / "sentinel-XXXXXX").string();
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

using Pairs = std::map<std::string, std::string>;

// A child process. One of its output streams comes back to us through a pipe.
class Child {
 public:
  Child(std::vector<std::string> command, int stream, const Pairs& environment = {}) {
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
      ::prctl(PR_SET_PDEATHSIG, SIGKILL);   // a crashed test must not leave programs behind
      ::dup2(child_end.get(), stream);
      ::setenv("NK_SIM", "1", 1);
      for (const char* name : {"NOTIFY_SOCKET", "WATCHDOG_USEC", "WATCHDOG_PID", "JOURNAL_STREAM",
                               "MQTT_PASSWORD"}) {
        ::unsetenv(name);
      }
      for (const auto& [name, value] : environment) ::setenv(name.c_str(), value.c_str(), 1);
      ::execvp(argv[0], argv.data());
      ::_exit(127);
    }
  }
  ~Child() {
    if (pid_ > 0) {
      ::kill(pid_, SIGKILL);
      ::waitpid(pid_, nullptr, 0);
    }
  }
  Child(const Child&) = delete;
  Child& operator=(const Child&) = delete;

  int fd() const { return output_.get(); }
  void signal(int number) const {
    if (pid_ > 0) ::kill(pid_, number);
  }

  // The exit code, or nullopt if the program is still running when the time is over.
  std::optional<int> wait(std::chrono::milliseconds timeout) {
    const auto deadline = Clock::now() + timeout;
    int status = 0;
    while (::waitpid(pid_, &status, WNOHANG) == 0) {
      if (Clock::now() > deadline) return std::nullopt;
      ::poll(nullptr, 0, 10);
    }
    pid_ = -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
  }

 private:
  nk::UniqueFd output_;
  pid_t pid_ = -1;
};

// A port where nobody listens: we take one, and close it again.
inline std::uint16_t unused_port() { return nk::local_port(nk::tcp_listen(0).get()); }

inline std::string tool(const std::string& name) {
  const auto here = std::filesystem::absolute(__FILE__).parent_path();
  return (here / ".." / ".." / ".." / "tools" / name).lexically_normal().string();
}

// The course's test broker. With a fixed port it can go away and come back in the same place.
class Broker {
 public:
  explicit Broker(std::uint16_t port = 0, const std::vector<std::string>& options = {})
      : port_(port != 0 ? port : unused_port()), child_(command(port_, options), STDOUT_FILENO) {
    const auto deadline = Clock::now() + kPatience;
    while (Clock::now() < deadline) {       // ready as soon as somebody opens the door
      try {
        nk::tcp_connect("127.0.0.1", port_);
        return;
      } catch (const std::system_error&) {
        ::poll(nullptr, 0, 20);
      }
    }
    throw std::runtime_error("mini_broker.py did not start");
  }
  std::uint16_t port() const { return port_; }
  void signal(int number) const { child_.signal(number); }

 private:
  static std::vector<std::string> command(std::uint16_t port, const std::vector<std::string>& options) {
    std::vector<std::string> all{"python3", tool("mini_broker.py"), "--port", std::to_string(port)};
    all.insert(all.end(), options.begin(), options.end());
    return all;
  }
  std::uint16_t port_;
  Child child_;
};

// The settings that every test starts from: short times, free ports, no TLS.
inline Pairs settings(const TempDir& dir, std::uint16_t broker_port) {
  return {{"device_id", "bench-7"},     {"broker", "127.0.0.1"},
          {"port", std::to_string(broker_port)}, {"tls", "false"},
          {"interval_s", "1"},          {"save_every_s", "1"},
          {"spool_file", dir.file("spool")},     {"http_port", "0"},
          {"discovery_port", "0"},      {"lan_address", "127.0.0.1"}};
}

// The program under test.
class Sentinel {
 public:
  // Every test program sets this to its milestone. If the log says "TODO 3a" and the milestone is 3
  // or later, waiting longer is pointless, so we give up early and say what is missing.
  static inline char milestone = '8';

  Sentinel(const TempDir& dir, const Pairs& pairs, const Pairs& environment = {})
      : child_(command(dir, pairs), STDERR_FILENO, environment) {}

  // Reads the log until a NEW line contains the text, and returns that line.
  std::string logged(const std::string& text, std::chrono::milliseconds patience = kPatience) {
    auto deadline = Clock::now() + patience;
    while (true) {
      while (next_ < log_.size()) {
        const std::string line = log_[next_++];
        if (line.find(text) != std::string::npos) return line;
      }
      if (open_todo()) deadline = std::min(deadline, Clock::now() + 1500ms);
      if (!read_more(deadline)) complain("sentinel never logged \"" + text + "\"");
    }
  }

  // Waits until the LEDs look like this, for example "yellow" or "red yellow" or "" for all off.
  void shows(const std::string& leds, std::chrono::milliseconds patience = kPatience) {
    auto deadline = Clock::now() + patience;
    while (leds_ != leds) {
      if (open_todo()) deadline = std::min(deadline, Clock::now() + 1500ms);
      if (!read_more(deadline)) {
        complain("the LEDs should show \"" + leds + "\", but they show \"" + leds_ + "\"");
      }
    }
  }

  // Reads what is there and returns how often the text is in the whole log.
  int count(const std::string& text) {
    while (readable(child_.fd(), 0ms) && read_more(Clock::now())) {}
    return static_cast<int>(std::count_if(log_.begin(), log_.end(), [&](const std::string& line) {
      return line.find(text) != std::string::npos;
    }));
  }

  // For everybody who waits for something else than the log: gives up if a needed TODO is open.
  void check_todo() {
    count("");
    if (!open_todo()) return;
    if (todo_seen_ == Clock::time_point{}) todo_seen_ = Clock::now();
    if (Clock::now() - todo_seen_ > 1500ms) complain("this cannot work yet");
  }

  // Waits until at least this many readings are on the card.
  void on_card(int wanted) {
    const std::string words = "waiting on the card: ";
    while (true) {
      const std::string line = logged(words);
      if (std::stoi(line.substr(line.find(words) + words.size())) >= wanted) return;
    }
  }

  void signal(int number) const { child_.signal(number); }

  // SIGTERM, and then the program has to end by itself, with exit code 0.
  void stop(std::chrono::milliseconds within = 10s) {
    child_.signal(SIGTERM);
    const auto code = child_.wait(within);
    if (!code) complain("sentinel was still running " + std::to_string(within.count()) + " ms after SIGTERM");
    if (*code != 0) complain("after SIGTERM the exit code was " + std::to_string(*code) + ", not 0");
    while (read_more(Clock::now() + 100ms)) {}
  }

  // The ports from the line "status page on port 8080, discovery on port 7011".
  std::uint16_t page_port() { return port_after("status page on port "); }
  std::uint16_t discovery_port() { return port_after("discovery on port "); }

  [[noreturn]] void complain(const std::string& problem) {
    std::string text = problem;
    if (const auto todo = open_todo()) text += "\n        Still open: " + *todo;
    text += "\n        The end of its log:";
    if (log_.empty()) text += " (empty)";
    for (std::size_t i = log_.size() > 20 ? log_.size() - 20 : 0; i < log_.size(); ++i) {
      text += "\n          " + log_[i];
    }
    throw nktest::Failure{text};
  }

 private:
  static std::vector<std::string> command(const TempDir& dir, const Pairs& pairs) {
    std::ofstream file(dir.file("sentinel.conf"));
    for (const auto& [key, value] : pairs) file << key << " = " << value << "\n";
    return {std::string(LAB_BIN_DIR) + "/lab_sentinel", dir.file("sentinel.conf")};
  }

  std::optional<std::string> open_todo() const {
    for (const std::string& line : log_) {
      if (line.starts_with("TODO ") && line.size() > 5 && line[5] <= milestone) return line;
    }
    return std::nullopt;
  }

  // One more piece of the log. False: the time is over, or the program has ended.
  bool read_more(Clock::time_point deadline) {
    if (!nk::detail::wait_ready(child_.fd(), POLLIN, deadline)) return false;
    char buffer[4096];
    const ssize_t n = ::read(child_.fd(), buffer, sizeof buffer);
    if (n <= 0) return false;
    partial_.append(buffer, static_cast<std::size_t>(n));
    for (std::size_t end; (end = partial_.find('\n')) != std::string::npos; partial_.erase(0, end + 1)) {
      log_.push_back(partial_.substr(0, end));
      note_led(log_.back());
    }
    return true;
  }

  // The simulated bench reports every LED: "[red] ON", "[red] off".
  void note_led(const std::string& line) {
    for (const std::string colour : {"red", "yellow", "green"}) {
      if (line == "[" + colour + "] ON") lit_[colour] = true;
      if (line == "[" + colour + "] off") lit_[colour] = false;
    }
    leds_.clear();
    for (const std::string colour : {"red", "yellow", "green"}) {
      if (lit_[colour]) leds_ += (leds_.empty() ? "" : " ") + colour;
    }
  }

  std::uint16_t port_after(const std::string& words) {
    while (true) {                               // in the whole log: the line may be old news
      for (const std::string& line : log_) {
        const auto found = line.find(words);
        if (found != std::string::npos) return static_cast<std::uint16_t>(std::stoi(line.substr(found + words.size())));
      }
      logged(words);
    }
  }

  Child child_;
  std::string partial_;
  std::vector<std::string> log_;
  std::size_t next_ = 0;
  std::map<std::string, bool> lit_;
  std::string leds_;
  Clock::time_point todo_seen_{};
};

inline nk::Bytes bytes(std::string_view text) { return nk::Bytes(text.begin(), text.end()); }

// Another client of the broker, which writes down everything it hears.
class Watcher {
 public:
  explicit Watcher(std::unique_ptr<nk::Stream> stream) : client_(std::move(stream), options()) {
    client_.on_message([this](const nk::MqttMessage& message) { heard_.push_back(message); });
    client_.connect(10s);
    client_.subscribe("sentinel/bench-7/#", 0);
  }
  explicit Watcher(const Broker& broker)
      : Watcher(std::make_unique<nk::TcpStream>(nk::tcp_connect("127.0.0.1", broker.port()))) {}

  // Waits for the next message with this last topic level: "status", "telemetry" or "command".
  nk::MqttMessage hear(const std::string& level, Sentinel& sentinel) {
    const auto deadline = Clock::now() + kPatience;
    while (Clock::now() < deadline) {
      for (; next_ < heard_.size(); ++next_) {
        if (heard_[next_].topic == "sentinel/bench-7/" + level) return heard_[next_++];
      }
      client_.poll(50ms);
      sentinel.check_todo();
    }
    sentinel.complain("no message on sentinel/bench-7/" + level + " within 20 seconds");
  }
  void hear_status(const std::string& text, Sentinel& sentinel) {
    std::string got;
    while ((got = nk::to_text(hear("status", sentinel).payload)) != text) {}
  }

  // Everything that is still on its way, until it has been quiet for a moment.
  void drain() {
    std::size_t before = 0;
    do {
      before = heard_.size();
      for (int i = 0; i < 6; ++i) client_.poll(50ms);
    } while (heard_.size() != before);
  }

  // The payloads of all readings so far.
  std::vector<std::string> readings() const {
    std::vector<std::string> all;
    for (const auto& message : heard_) {
      if (message.topic == "sentinel/bench-7/telemetry") all.push_back(nk::to_text(message.payload));
    }
    return all;
  }

  void command(const std::string& json, bool retain = false) {
    client_.publish({"sentinel/bench-7/command", bytes(json), 1, retain});
    client_.poll(10ms);
  }

 private:
  static nk::MqttOptions options() {
    nk::MqttOptions options;
    options.client_id = "watcher-" + std::to_string(::getpid());
    return options;
  }
  std::vector<nk::MqttMessage> heard_;
  std::size_t next_ = 0;
  nk::MqttClient client_;
};

// The simulated sensor plays the same curve in every run, so we know which value must follow which.
// Repetitions are allowed ("at least once"), holes and a wrong order are not.
class Curve {
 public:
  // Feeds the next reading. Fails if a value is missing before it.
  void follow(const std::string& json) {
    const double value = std::stod(nk::parse_flat_json(json).at("value"));
    const auto time = std::stoll(nk::parse_flat_json(json).at("time_ms"));
    if (time == last_time_) return;                       // the same reading once more
    require(time > last_time_, "readings arrive in the wrong order: " + json);
    last_time_ = time;
    const double expected = std::round(sensor_.read().value * 1000) / 1000;
    require(std::abs(value - expected) < 1e-9,
            "reading number " + std::to_string(count_ + 1) + " has the value " + std::to_string(value) +
                ", but the sensor measured " + std::to_string(expected) + " here. A reading was lost.");
    ++count_;
  }
  void restart() { sensor_ = nk::SimulatedSensor(); }     // the program was started again
  std::size_t count() const { return count_; }

 private:
  nk::SimulatedSensor sensor_;
  long long last_time_ = 0;
  std::size_t count_ = 0;
};

// A broker that the test plays by hand, packet by packet. It sees the order of things.
class HandBroker {
 public:
  HandBroker() : listener_(nk::tcp_listen(0)) {}
  std::uint16_t port() const { return nk::local_port(listener_.get()); }

  void accept(Sentinel& sentinel) {
    const auto deadline = Clock::now() + kPatience;
    while (!readable(listener_.get(), 100ms)) {
      sentinel.check_todo();
      if (Clock::now() > deadline) sentinel.complain("sentinel never connected to the broker");
    }
    client_ = nk::tcp_accept(listener_.get()).fd;
    decoder_ = {};
  }
  // The next packet that is not a ping, or nullopt if none came in time.
  std::optional<nk::MqttPacket> next(std::chrono::milliseconds patience = kPatience) {
    const auto deadline = Clock::now() + patience;
    std::uint8_t buffer[4096];
    while (true) {
      while (auto packet = decoder_.next()) {
        if (packet->type != nk::mqtt_type::Pingreq) return packet;
        say({0xD0, 0});
      }
      if (!nk::detail::wait_ready(client_.get(), POLLIN, deadline)) return std::nullopt;
      const std::size_t n = nk::recv_some(client_.get(), buffer);
      if (n == 0) return std::nullopt;
      decoder_.feed({buffer, n});
    }
  }
  void say(const nk::Bytes& data) { nk::send_all(client_.get(), data); }
  void hang_up() { client_.reset(); }
  // The rude way: the client's next write fails, although our last words are still there to read.
  void slam_the_door() {
    const linger rude{1, 0};
    ::setsockopt(client_.get(), SOL_SOCKET, SO_LINGER, &rude, sizeof rude);
    client_.reset();
  }

  // CONNECT, SUBSCRIBE and the "online" message, with friendly answers.
  void welcome(Sentinel& sentinel) {
    accept(sentinel);
    expect(nk::mqtt_type::Connect, sentinel);
    say({0x20, 2, 0, 0});
    const auto subscribe = expect(nk::mqtt_type::Subscribe, sentinel);
    say({0x90, 3, subscribe.body[0], subscribe.body[1], 1});
    say(nk::encode_puback(nk::parse_publish(expect(nk::mqtt_type::Publish, sentinel)).second));
  }
  nk::MqttPacket expect(std::uint8_t type, Sentinel& sentinel) {
    const auto packet = next();
    if (!packet) sentinel.complain("the broker expected a packet of type " + std::to_string(type) + ", and nothing came");
    if (packet->type != type) {
      sentinel.complain("the broker expected a packet of type " + std::to_string(type) + ", but type " +
                        std::to_string(packet->type) + " came");
    }
    return *packet;
  }

 private:
  nk::UniqueFd listener_, client_;
  nk::MqttDecoder decoder_;
};

}  // namespace rig
