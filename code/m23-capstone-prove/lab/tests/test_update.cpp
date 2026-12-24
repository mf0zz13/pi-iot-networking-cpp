// A signed update of the running device, fetched through a bad network, in the middle of an outage.
#include "rig.hpp"

using namespace rig;

namespace {

int run(const std::vector<std::string>& command) {
  Child child(command, STDOUT_FILENO);
  const auto code = child.wait(30s);
  require(code.has_value(), command[0] + " did not finish within 30 seconds");
  return *code;
}

std::string make_release_script() {
  return (std::filesystem::absolute(__FILE__).parent_path() / "../../update/make_release.sh").lexically_normal();
}

}  // namespace

TEST_CASE("an update that was damaged on the way is refused; the good one costs no reading") {
  const TempDir dir;
  const std::string base = dir.file("opt"), key = dir.file("key.pem"), pub = dir.file("public.pem");

  // The factory: a key pair, and version 1.0.0 on the device.
  CHECK_EQ(run({"openssl", "genpkey", "-algorithm", "ed25519", "-out", key}), 0);
  CHECK_EQ(run({"openssl", "pkey", "-in", key, "-pubout", "-out", pub}), 0);
  const std::string program = dir.file("sentinel");
  CHECK_EQ(run({"strip", "-o", program, built("lab_sentinel")}), 0);
  std::filesystem::create_directories(base + "/releases/1.0.0");
  std::filesystem::copy_file(program, base + "/releases/1.0.0/sentinel");
  CHECK_EQ(run({built("lab_updater"), "activate", base, "1.0.0"}), 0);

  // The device is working.
  const Broker broker;
  Chaos line(broker.port());
  line.try_out(false);
  Watcher watcher(broker);
  Curve curve;
  std::size_t next = 0;
  auto sentinel = std::make_unique<Sentinel>(dir, settings(dir, line.port()), base + "/current/sentinel");
  sentinel->logged("version 1.0.0");
  for (int i = 0; i < 2; ++i) watcher.hear("telemetry", *sentinel);
  line.order("refuse");
  line.order("cut");
  sentinel->on_card(2);
  follow_all(curve, next, watcher, *sentinel);
  const std::size_t before = curve.count();

  // Version 1.1.0 lies on a web server, and the way there is bad.
  const std::string release = dir.file("release");
  std::filesystem::create_directories(release);
  const WebServer web(release);
  Chaos road(web.port());
  const std::string url = "http://127.0.0.1:" + std::to_string(road.port());
  // With SAN=1 the program has the memory checkers inside, and is bigger than the 1 MiB that
  // http_get() accepts. Then something small travels, and the real program replaces it below.
  const bool too_big = std::filesystem::file_size(program) > (1 << 20);
  const std::string parcel = too_big ? pub : program;
  CHECK_EQ(run({"bash", make_release_script(), key, "1.1.0", parcel, url, release}), 0);
  const std::vector<std::string> install{built("lab_updater"), "install", base, pub, url + "/manifest.json"};

  road.order("corrupt 300");
  require(run(install) != 0, "a damaged update was installed");
  CHECK_EQ(std::filesystem::read_symlink(base + "/current").string(), "releases/1.0.0");
  road.order("clear");
  CHECK_EQ(run(install), 0);
  if (too_big) {
    std::filesystem::copy_file(program, base + "/releases/1.1.0/sentinel", std::filesystem::copy_options::overwrite_existing);
  }
  CHECK_EQ(std::filesystem::read_symlink(base + "/current").string(), "releases/1.1.0");

  // systemd's part: stop, start. The readings of the outage are on the card.
  sentinel->stop();
  sentinel = std::make_unique<Sentinel>(dir, settings(dir, line.port()), base + "/current/sentinel");
  const std::string hello = sentinel->logged("version 1.1.0, ");
  const std::string words = "version 1.1.0, ";
  const int saved = std::stoi(hello.substr(hello.find(words) + words.size()));
  require(saved >= 2, "the readings of the outage should be on the card, but it has " + std::to_string(saved));
  line.order("clear");
  // The first of them may be one that we have seen: it was on its way when the line was cut.
  for (int i = 0; i < saved; ++i) curve.follow(nk::to_text(watcher.hear("telemetry", *sentinel).payload));
  require(curve.count() + 1 >= before + static_cast<std::size_t>(saved), "readings of the outage are missing");
  curve.restart();
  for (int i = 0; i < 2; ++i) curve.follow(nk::to_text(watcher.hear("telemetry", *sentinel).payload));
}

TEST_MAIN()
