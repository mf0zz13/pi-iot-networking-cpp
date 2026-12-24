// Milestone 8: TLS on the line, and good manners towards systemd.
#include <sys/socket.h>
#include <sys/un.h>

#include <cstring>

#include "nk/tls.hpp"
#include "rig.hpp"

using namespace rig;

namespace {

// Plays systemd: the socket that $NOTIFY_SOCKET names.
class NotifySocket {
 public:
  explicit NotifySocket(const TempDir& dir) : path_(dir.file("notify")) {
    fd_.reset(::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0));
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::strncpy(address.sun_path, path_.c_str(), sizeof address.sun_path - 1);
    if (::bind(fd_.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) nk::throw_errno("bind");
  }
  const std::string& path() const { return path_; }
  // Waits for exactly this message, and counts the others.
  void hear(const std::string& wanted, Sentinel& sentinel, std::chrono::milliseconds patience = kPatience) {
    const auto deadline = Clock::now() + patience;
    while (true) {
      sentinel.check_todo();
      if (readable(fd_.get(), 100ms)) {
        char text[256];
        const ssize_t n = ::recv(fd_.get(), text, sizeof text, 0);
        heard_.emplace_back(text, static_cast<std::size_t>(std::max<ssize_t>(n, 0)));
        if (heard_.back() == wanted) return;
      }
      if (Clock::now() > deadline) sentinel.complain("systemd is still waiting for \"" + wanted + "\"");
    }
  }
  bool heard(const std::string& text) const { return std::find(heard_.begin(), heard_.end(), text) != heard_.end(); }

 private:
  std::string path_;
  nk::UniqueFd fd_;
  std::vector<std::string> heard_;
};

const std::string& certificates() {
  static const TempDir dir;
  static const bool made = [] {
    Child script({"bash", tool("make_test_certs.sh"), dir.str()}, STDOUT_FILENO);
    if (script.wait(30s) != 0) throw std::runtime_error("make_test_certs.sh failed");
    return true;
  }();
  (void)made;
  static const std::string path = dir.str();
  return path;
}

Pairs with_tls(Pairs pairs, const std::string& ca) {
  pairs["tls"] = "true";
  pairs["ca_file"] = certificates() + "/" + ca;
  return pairs;
}

}  // namespace

TEST_CASE("over TLS, with a CA of our own: online, and readings arrive") {
  Sentinel::milestone = '8';
  const TempDir dir;
  const Broker broker(0, {"--cert", certificates() + "/server.pem", "--key", certificates() + "/server.key"});
  const auto context = nk::TlsContext::client(certificates() + "/ca.pem");
  Watcher watcher(nk::TlsStream::connect(context, nk::tcp_connect("127.0.0.1", broker.port()), "localhost"));
  Pairs pairs = with_tls(settings(dir, broker.port()), "ca.pem");
  pairs["broker"] = "localhost";
  Sentinel sentinel(dir, pairs);
  watcher.hear_status("online", sentinel);
  watcher.hear("telemetry", sentinel);
  sentinel.shows("green");
}

TEST_CASE("a broker with a certificate from a stranger, or for another name, gets nothing from us") {
  const TempDir dir;
  const Broker broker(0, {"--cert", certificates() + "/server.pem", "--key", certificates() + "/server.key"});
  {
    Sentinel sentinel(dir, with_tls(settings(dir, broker.port()), "wrong-ca.pem"));
    sentinel.logged("certificate");
    sentinel.logged("Connecting --ConnectFailed--> Backoff");
    sentinel.shows("red yellow");
  }
  const Broker impostor(0, {"--cert", certificates() + "/wronghost.pem", "--key", certificates() + "/wronghost.key"});
  Sentinel sentinel(dir, with_tls(settings(dir, impostor.port()), "ca.pem"));
  sentinel.logged("certificate");
  sentinel.logged("Connecting --ConnectFailed--> Backoff");
}

TEST_CASE("systemd hears READY without a broker, then signs of life, then STOPPING") {
  const TempDir dir;
  NotifySocket systemd(dir);
  Sentinel sentinel(dir, settings(dir, unused_port()),
                    {{"NOTIFY_SOCKET", systemd.path()}, {"WATCHDOG_USEC", "1000000"}});
  systemd.hear("READY=1", sentinel);
  require(!systemd.heard("WATCHDOG=1"), "READY=1 comes first");
  for (int i = 0; i < 3; ++i) systemd.hear("WATCHDOG=1", sentinel);
  sentinel.stop();
  systemd.hear("STOPPING=1", sentinel);
}

TEST_CASE("a device in Fault never says READY, so that systemd can go back to the last release") {
  const TempDir dir;
  NotifySocket systemd(dir);
  Pairs pairs = settings(dir, 1883);
  pairs.erase("broker");
  Sentinel sentinel(dir, pairs, {{"NOTIFY_SOCKET", systemd.path()}});
  sentinel.logged("Booting --BootFailed--> Fault");
  sentinel.stop();
  try {
    systemd.hear("READY=1", sentinel, 200ms);
  } catch (const nktest::Failure&) {
    return;
  }
  throw nktest::Failure{"READY=1 was sent although boot() had failed"};
}

TEST_CASE("SIGTERM in the worst moment: a broker that accepts us and then says nothing") {
  const TempDir dir;
  const nk::UniqueFd silent = nk::tcp_listen(0);
  Sentinel sentinel(dir, settings(dir, nk::local_port(silent.get())));
  sentinel.logged("Booting --BootOk--> Connecting");
  require(readable(silent.get(), kPatience), "sentinel should be connecting now");
  sentinel.stop(12s);
}

TEST_CASE("after SIGTERM the last reading is on the card or at the broker") {
  const TempDir dir;
  Pairs pairs = settings(dir, unused_port());
  pairs["save_every_s"] = "3600";                   // so only the goodbye can save them
  {
    Sentinel sentinel(dir, pairs);
    sentinel.logged("Connecting --ConnectFailed--> Backoff");
    sentinel.stop();
  }
  Sentinel sentinel(dir, pairs);
  const std::string line = sentinel.logged("readings from last time");
  if (line.find("dev, 0 readings") != std::string::npos) sentinel.complain("the readings of the first run are gone");
}

TEST_MAIN()
