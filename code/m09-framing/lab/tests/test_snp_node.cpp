// Tests the node: first receive_and_answer() (TODO 8) with a hub played by the test, then the whole
// program, which needs all of your TODOs.
#include <signal.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include "nktest.hpp"
#include "watchdog.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wreturn-type"   // only a real main() may end without a return
#define main snp_node_main                       // this program has a main() of its own
#include "snp_node.cpp"
#undef main
#pragma GCC diagnostic pop

using nk::Bytes;
using nk::ByteView;
using nk::Frame;
using nk::MsgType;

// ---- helpers ---------------------------------------------------------------------------------

static Bytes frames(const std::vector<Frame>& list) {
  Bytes stream;
  for (const Frame& frame : list) {
    const Bytes one = nk::encode_frame(frame);
    stream.insert(stream.end(), one.begin(), one.end());
  }
  return stream;
}
static Frame hello() { return {MsgType::Hello, text_payload("hub")}; }
static Frame command(const std::string& text) { return {MsgType::Command, text_payload(text)}; }

// "Hello sentinel", "Ack", "Error unknown command" ... Telemetry has no text here, it changes.
static std::string name(const Frame& frame) {
  const char* const names[] = {"?", "Hello", "Ack", "Telemetry", "Command", "Ping", "Pong", "Error"};
  const std::string type = names[static_cast<int>(frame.type)];
  return frame.type == MsgType::Telemetry || frame.payload.empty() ? type : type + " " + nk::to_text(frame.payload);
}

// The hub's end of a connection. It has a decoder of its own, so it needs TODO 1 to 4.
class Hub {
 public:
  explicit Hub(nk::UniqueFd fd) : fd_(std::move(fd)) {}

  void send(ByteView data) { nk::send_all(fd_.get(), data); }
  void hang_up() { fd_.reset(); }

  // The next frame as text; "(no answer)" or "(closed)" if there is none.
  std::string hear(std::chrono::milliseconds patience = 3s) {
    nk::set_io_timeout(fd_.get(), patience);
    std::array<std::uint8_t, 512> chunk{};
    try {
      while (true) {
        if (const auto frame = decoder_.next()) return name(*frame);
        const std::size_t count = nk::recv_some(fd_.get(), chunk);
        if (count == 0) return "(closed)";
        decoder_.feed(ByteView(chunk).first(count));
      }
    } catch (const std::system_error& problem) {
      return problem.code().value() == EAGAIN ? "(no answer)" : "(closed)";
    }
  }
  // The same without telemetry, which may come at any time. But an answer is due before long.
  std::string hear_reply() {
    for (int frames = 0; frames < 3; ++frames) {
      const std::string what = hear();
      if (what != "Telemetry") return what;
    }
    return "(only telemetry, and no answer)";
  }

 private:
  nk::UniqueFd fd_;
  nk::FrameDecoder decoder_;
};

// Your function on one end, a hub on the other, and no node program in between.
struct Rig {
  Rig() : listener(nk::tcp_listen(0)), hub(nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()))),
          node(nk::tcp_accept(listener.get()).fd) {}
  nk::UniqueFd listener;
  Hub hub;
  nk::UniqueFd node;
  nk::FakeOutput red, yellow, green;
  NodeSession session{red, yellow, green};
  nk::FrameDecoder decoder;

  bool turn() {
    const Watchdog dog("receive_and_answer() does not return. It should receive ONCE, answer what is\n"
                       "        complete, and return true, also if nothing is complete yet.");
    return receive_and_answer(node.get(), decoder, session);
  }
};

// ---- receive_and_answer ----------------------------------------------------------------------

TEST_CASE("TODO 8: one frame in, one answer out") {
  Rig rig;
  rig.hub.send(frames({hello()}));
  CHECK_EQ(rig.turn(), true);
  CHECK_EQ(rig.hub.hear(), "Hello sentinel");
}

TEST_CASE("TODO 8: three frames in one receive get three answers at once") {
  Rig rig;
  rig.hub.send(frames({hello(), command("red on"), command("purple on")}));
  CHECK_EQ(rig.turn(), true);
  for (const char* expected : {"Hello sentinel", "Ack", "Error unknown command"}) {
    const std::string got = rig.hub.hear(300ms);
    if (got != expected) {
      throw nktest::Failure{"three frames came with one receive, and one call must answer all of them.\n"
                            "        Expected \"" + std::string(expected) + "\", got \"" + got +
                            "\". Do you call next() until it returns nullopt?"};
    }
  }
  CHECK_EQ(rig.red.get(), true);
}

TEST_CASE("TODO 8: half a frame is no answer and no error") {
  Rig rig;
  const Bytes stream = frames({hello()});
  rig.hub.send(ByteView(stream).first(5));
  CHECK_EQ(rig.turn(), true);
  CHECK_EQ(rig.hub.hear(100ms), "(no answer)");
  rig.hub.send(ByteView(stream).subspan(5));
  CHECK_EQ(rig.turn(), true);
  CHECK_EQ(rig.hub.hear(), "Hello sentinel");
}

TEST_CASE("TODO 8: false when the hub hangs up, also in the middle of a frame") {
  Rig rig;
  rig.hub.send(ByteView(frames({hello()})).first(5));
  CHECK_EQ(rig.turn(), true);
  rig.hub.hang_up();
  CHECK_EQ(rig.turn(), false);
}

TEST_CASE("TODO 8: errors are for the caller, and good frames in front are answered first") {
  Rig rig;
  Bytes stream = frames({hello(), {MsgType::Ping, {'4', '2'}}});
  for (const std::uint8_t byte : nk::as_bytes("garbage!")) stream.push_back(byte);
  rig.hub.send(stream);
  CHECK_THROWS(rig.turn(), nk::ParseError);
  CHECK_EQ(rig.hub.hear(), "Hello sentinel");
  CHECK_EQ(rig.hub.hear(), "Pong 42");
}

// ---- the whole program -----------------------------------------------------------------------

// Starts lab_snp_node on a free port, with pretend LEDs, and stops it at the end of the test.
class Node {
 public:
  Node() {
    int ends[2];
    if (::pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("test: pipe2");
    output_.reset(ends[0]);
    nk::UniqueFd child_end(ends[1]);
    pid_ = ::fork();
    if (pid_ < 0) nk::throw_errno("test: fork");
    if (pid_ == 0) {
      ::prctl(PR_SET_PDEATHSIG, SIGKILL);   // a crashed test must not leave nodes behind
      ::dup2(child_end.get(), STDOUT_FILENO);
      ::dup2(child_end.get(), STDERR_FILENO);   // the pretend LEDs report there
      ::setenv("NK_SIM", "1", 1);
      const std::string program = std::string(LAB_BIN_DIR) + "/lab_snp_node";
      ::execl(program.c_str(), "snp_node", "127.0.0.1", "0", nullptr);
      ::_exit(127);
    }
    child_end.reset();   // only the node may hold the writing end now, or we would never see its end
    const std::string first = line();
    const std::string start = "SNP node on 127.0.0.1 port ";
    if (!first.starts_with(start)) {
      stop();
      throw nktest::Failure{"snp_node did not start. It said: " + first};
    }
    port_ = parse_port(first.substr(start.size())).value_or(0);
  }
  ~Node() { stop(); }
  Node(const Node&) = delete;
  Node& operator=(const Node&) = delete;

  Hub call() const { return Hub(nk::tcp_connect("127.0.0.1", port_)); }

  // Reads what the node prints until a line contains `what`. Returns all the lines on the way.
  std::string printed_until(const std::string& what) {
    std::string all;
    while (true) {
      const std::string text = line();
      all += text + "\n";
      if (text.find(what) != std::string::npos) return all;
      if (text.empty()) throw nktest::Failure{"the node ended. It should have printed \"" + what + "\""};
    }
  }

 private:
  std::string line() {
    const Watchdog dog("The node program does not print what this test waits for.");
    std::string text;
    char c = 0;
    while (::read(output_.get(), &c, 1) == 1 && c != '\n') text += c;
    return text;
  }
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

TEST_CASE("the node: Hello, telemetry at once, commands, and dark LEDs at the end") {
  Node node;
  Hub hub = node.call();
  hub.send(frames({hello()}));
  CHECK_EQ(hub.hear(), "Hello sentinel");
  CHECK_EQ(hub.hear(), "Telemetry");
  hub.send(frames({command("red on"), command("green on")}));
  CHECK_EQ(hub.hear_reply(), "Ack");
  CHECK_EQ(hub.hear_reply(), "Ack");
  node.printed_until("[green] ON");
  hub.hang_up();
  const std::string end = node.printed_until("[green] off");
  CHECK(end.find("[red] off") != std::string::npos);   // rule 6 of the specification
}

TEST_CASE("the node: drops a bad hub, and the next one is served") {
  Node node;
  Hub browser = node.call();
  browser.send(nk::as_bytes("GET / HTTP/1.1\r\n\r\n"));
  CHECK_EQ(browser.hear(), "(closed)");
  Hub impatient = node.call();
  impatient.send(frames({command("red on")}));   // without a Hello
  CHECK_EQ(impatient.hear(), "(closed)");
  Hub polite = node.call();
  polite.send(frames({hello()}));
  CHECK_EQ(polite.hear(), "Hello sentinel");
}

TEST_CASE("the node: a Hello that comes in drops has 5 seconds, and not 5 seconds for each drop") {
  Node node;
  Hub slow = node.call();
  const Bytes stream = frames({{MsgType::Hello, Bytes(100, 'x')}});
  const auto start = Clock::now();
  for (std::size_t i = 0; i < 4; ++i) {   // a drop every 1.2 seconds, the last one after 3.6
    if (i > 0) std::this_thread::sleep_for(1200ms);
    slow.send(ByteView(stream).subspan(i, 1));
  }
  CHECK_EQ(slow.hear(), "(closed)");
  const auto took = Clock::now() - start;
  CHECK(took > 4500ms);
  CHECK(took < 6500ms);
}

TEST_MAIN()
