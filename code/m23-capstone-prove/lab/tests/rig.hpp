// Shared by the acceptance tests. Most of it comes from the rig of module 22: it starts the real
// device, lab_sentinel, on a simulated bench, and watches it from the outside. New in this module:
// the ChaosProxy and the WebServer as programs of their own, certificates, and releases.
#pragma once
#include <arpa/inet.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/prctl.h>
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
#include "nk/framing.hpp"
#include "nk/json.hpp"
#include "nk/mqtt.hpp"
#include "nk/sensor.hpp"
#include "nk/stream.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nk/tls.hpp"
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

// A child process. One of its output streams comes back to us through a pipe, and what we tell()
// arrives at its standard input.
class Child {
 public:
  Child(std::vector<std::string> command, int stream, const Pairs& environment = {}) {
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("pipe2");
    output_.reset(ends[0]);
    const nk::UniqueFd child_end(ends[1]);
    if (::pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("pipe2");
    const nk::UniqueFd child_input(ends[0]);
    input_.reset(ends[1]);
    std::vector<char*> argv;
    for (auto& word : command) argv.push_back(word.data());
    argv.push_back(nullptr);
    pid_ = ::fork();
    if (pid_ < 0) nk::throw_errno("fork");
    if (pid_ == 0) {
      ::prctl(PR_SET_PDEATHSIG, SIGKILL);   // a crashed test must not leave programs behind
      ::signal(SIGPIPE, SIG_DFL);
      ::dup2(child_input.get(), STDIN_FILENO);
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
  void tell(const std::string& line) const {
    ::signal(SIGPIPE, SIG_IGN);             // if it is dead, the missing answer will tell
    const std::string text = line + "\n";
    if (::write(input_.get(), text.data(), text.size()) < 0 && errno != EPIPE) nk::throw_errno("write");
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
  nk::UniqueFd output_, input_;
  pid_t pid_ = -1;
};

// A program of this lab.
inline std::string built(const std::string& name) { return std::string(LAB_BIN_DIR) + "/" + name; }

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

// The settings that every test starts from: short times, free ports, no TLS. `port` is where the
// device looks for its broker, and in this module that is the proxy.
inline Pairs settings(const TempDir& dir, std::uint16_t broker_port) {
  return {{"device_id", "bench-7"},     {"broker", "127.0.0.1"},
          {"port", std::to_string(broker_port)}, {"tls", "false"},
          {"interval_s", "1"},          {"save_every_s", "1"},
          {"spool_file", dir.file("spool")},     {"http_port", "0"},
          {"discovery_port", "0"},      {"lan_address", "127.0.0.1"}};
}

// The device under test.
class Sentinel {
 public:
  // If the log says "TODO 3a", waiting longer is pointless, so we give up early.
  static inline char milestone = '8';   // only matters if you put your own device into device/

  // `program` is lab_sentinel itself, or the link of a release folder.
  Sentinel(const TempDir& dir, const Pairs& pairs, const std::string& program = built("lab_sentinel"))
      : child_(command(dir, pairs, program), STDERR_FILENO) {}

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
  static std::vector<std::string> command(const TempDir& dir, const Pairs& pairs,
                                          const std::string& program) {
    std::ofstream file(dir.file("sentinel.conf"));
    for (const auto& [key, value] : pairs) file << key << " = " << value << "\n";
    return {program, dir.file("sentinel.conf")};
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

// Certificates for a broker called "localhost", made once per test program.
inline const std::string& certificates() {
  static const TempDir dir;
  static const std::string path = [] {
    Child script({"bash", tool("make_test_certs.sh"), dir.str()}, STDOUT_FILENO);
    if (script.wait(30s) != 0) throw std::runtime_error("make_test_certs.sh failed");
    return dir.str();
  }();
  return path;
}

inline std::vector<std::string> with_certificate() {
  return {"--cert", certificates() + "/server.pem", "--key", certificates() + "/server.key"};
}

inline Pairs with_tls(Pairs pairs) {
  pairs["tls"] = "true";
  pairs["broker"] = "localhost";
  pairs["ca_file"] = certificates() + "/ca.pem";
  return pairs;
}

inline std::unique_ptr<nk::Stream> tls_stream(std::uint16_t port) {
  static const nk::TlsContext context = nk::TlsContext::client(certificates() + "/ca.pem");
  nk::UniqueFd fd = nk::tcp_connect("127.0.0.1", port);
  nk::set_io_timeout(fd.get(), 10s);
  return nk::TlsStream::connect(context, std::move(fd), "localhost");
}

// Your proxy, as a program of its own.
class Chaos {
 public:
  explicit Chaos(std::uint16_t server_port)
      : child_({built("lab_chaos_proxy"), "0", "127.0.0.1", std::to_string(server_port)}, STDOUT_FILENO) {
    const std::string words = "proxy on port ";
    port_ = static_cast<std::uint16_t>(std::stoi(line_with(words).substr(words.size())));
  }
  std::uint16_t port() const { return port_; }

  // Before a whole device walks through the proxy, a small client tries whether it holds.
  void try_out(bool tls) const {
    try {
      std::unique_ptr<nk::Stream> stream;
      if (tls) stream = tls_stream(port_);
      else stream = std::make_unique<nk::TcpStream>(nk::tcp_connect("127.0.0.1", port_));
      nk::MqttOptions options;
      options.client_id = "trial";
      nk::MqttClient client(std::move(stream), options);
      client.connect(10s);
      client.disconnect();
    } catch (const std::exception& problem) {
      throw nktest::Failure{std::string("a client cannot talk to the broker through chaos_proxy: ") +
                            problem.what() + "\n        Get test_proxy to pass first."};
    }
  }

  // Gives an order, and waits until the proxy has confirmed it.
  void order(const std::string& text) {
    child_.tell(text);
    line_with("ok " + text);
  }

 private:
  std::string line_with(const std::string& words) {
    const auto deadline = Clock::now() + kPatience;
    while (true) {
      while (const auto line = lines_.next()) {
        if (line->starts_with(words)) return *line;
      }
      if (!nk::detail::wait_ready(child_.fd(), POLLIN, deadline)) {
        throw nktest::Failure{"chaos_proxy never said \"" + words + "\""};
      }
      std::uint8_t buffer[512];
      const ssize_t n = ::read(child_.fd(), buffer, sizeof buffer);
      if (n <= 0) {
        throw nktest::Failure{"chaos_proxy has ended while we waited for \"" + words +
                              "\". Its last words are above. A TODO that is still open?"};
      }
      lines_.feed({buffer, static_cast<std::size_t>(n)});
    }
  }
  Child child_;
  nk::LineDecoder lines_;
  std::uint16_t port_ = 0;
};

// Python's own web server, with the files of one folder.
class WebServer {
 public:
  explicit WebServer(const std::string& folder)
      : port_(unused_port()),
        child_({"python3", "-m", "http.server", std::to_string(port_), "--bind", "127.0.0.1",
                "--directory", folder}, STDOUT_FILENO) {
    const auto deadline = Clock::now() + kPatience;
    while (Clock::now() < deadline) {
      try {
        nk::tcp_connect("127.0.0.1", port_);
        return;
      } catch (const std::system_error&) {
        ::poll(nullptr, 0, 20);
      }
    }
    throw std::runtime_error("python3 -m http.server did not start");
  }
  std::uint16_t port() const { return port_; }

 private:
  std::uint16_t port_;
  Child child_;
};

// Broker, proxy, device and witness, over TLS. The witness sits at the broker and does not suffer.
struct Scene {
  TempDir dir;
  Broker broker{0, with_certificate()};
  Chaos proxy{broker.port()};
  bool carries = (proxy.try_out(true), true);
  Watcher watcher{tls_stream(broker.port())};
  Sentinel sentinel{dir, behind(proxy.port())};
  Curve curve;
  std::size_t next = 0;

  Pairs behind(std::uint16_t port) const {
    Pairs pairs = with_tls(settings(dir, port));
    pairs["keep_alive_s"] = "4";            // a dead line is noticed within this time
    return pairs;
  }
  void readings(int count) {
    for (int i = 0; i < count; ++i) watcher.hear("telemetry", sentinel);
  }
  // Compares everything that has arrived with what the sensor has measured.
  void judge(std::size_t at_least);
};

// Freezes the device and collects what is on its way. So we see every reading, and the result does
// not depend on who is faster.
inline void follow_all(Curve& curve, std::size_t& next, Watcher& watcher, const Sentinel& sentinel) {
  sentinel.signal(SIGSTOP);
  watcher.drain();
  const std::vector<std::string> readings = watcher.readings();
  for (; next < readings.size(); ++next) curve.follow(readings[next]);
  sentinel.signal(SIGCONT);
}

inline void Scene::judge(std::size_t at_least) {
  follow_all(curve, next, watcher, sentinel);
  require(curve.count() >= at_least, "only " + std::to_string(curve.count()) + " different readings arrived");
}

}  // namespace rig
