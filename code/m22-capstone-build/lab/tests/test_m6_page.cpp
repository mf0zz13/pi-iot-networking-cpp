// Milestone 6: the device tells everybody in the house how it is.
#include "nk/http.hpp"
#include "rig.hpp"
#include "status_page.hpp"

using namespace rig;

namespace {

nk::HttpResponse ask(std::uint16_t port, const std::string& request) {
  const nk::UniqueFd fd = nk::tcp_connect("127.0.0.1", port);
  nk::set_io_timeout(fd.get(), 10s);
  nk::send_all(fd.get(), nk::as_bytes(request));
  nk::HttpResponseParser parser;
  std::uint8_t buffer[4096];
  while (true) {
    const std::size_t n = nk::recv_some(fd.get(), buffer);
    if (n == 0) throw nktest::Failure{"the page closed the connection without an answer to:\n" + request};
    parser.feed({buffer, n});
    if (const auto response = parser.next()) return *response;
  }
}
std::string plain(const std::string& method, const std::string& target) {
  return method + " " + target + " HTTP/1.1\r\nHost: test\r\nContent-Length: 0\r\nConnection: close\r\n\r\n";
}
std::map<std::string, std::string> status(std::uint16_t port) {
  const nk::HttpResponse response = ask(port, plain("GET", "/api/status"));
  require(response.status == 200, "GET /api/status answers " + std::to_string(response.status) + ", not 200: " + response.body);
  CHECK_EQ(response.headers.at("Content-Type"), "application/json");
  return nk::parse_flat_json(response.body);
}

}  // namespace

TEST_CASE("facts as JSON: every field, and no temperature when there is none") {
  Snapshot s;
  s.device = "bench-7";
  s.version = "1.2.3";
  s.state = "Online";
  s.uptime_s = 60;
  s.waiting = 1;
  s.delivered = 5;
  s.dropped = 2;
  s.green = true;
  const std::map<std::string, std::string> want{
      {"device", "bench-7"}, {"version", "1.2.3"}, {"state", "Online"}, {"uptime_s", "60"},
      {"waiting", "1"},      {"delivered", "5"},   {"dropped", "2"},    {"red", "false"},
      {"yellow", "false"},   {"green", "true"}};
  auto got = nk::parse_flat_json(to_json(s));
  for (const auto& [key, value] : want) {
    require(got.contains(key), "to_json() has no \"" + key + "\": " + to_json(s));
    require(got[key] == value, "\"" + key + "\" should be " + value + ": " + to_json(s));
  }
  require(got.size() == want.size(), "without a reading there are exactly these ten fields: " + to_json(s));
  s.last = nk::Reading{"cpu_temperature", 48.6789, "C", 0};
  got = nk::parse_flat_json(to_json(s));
  require(got["cpu_temperature"] == "48.679", "the last reading goes in under its metric, with three decimals: " + to_json(s));
}

TEST_CASE("the page answers while there is no broker, and shows what is waiting") {
  Sentinel::milestone = '6';
  const TempDir dir;
  Sentinel sentinel(dir, settings(dir, unused_port()));
  sentinel.on_card(2);
  const auto facts = status(sentinel.page_port());
  CHECK_EQ(facts.at("device"), "bench-7");
  CHECK_EQ(facts.at("version"), "dev");
  CHECK_EQ(facts.at("delivered"), "0");
  CHECK_EQ(facts.at("green"), "false");
  require(std::stoi(facts.at("waiting")) >= 2, "\"waiting\" should be at least 2 and is " + facts.at("waiting"));
  const nk::HttpResponse page = ask(sentinel.page_port(), plain("GET", "/"));
  CHECK_EQ(page.status, 200);
  CHECK_EQ(page.headers.at("Content-Type"), "text/html; charset=utf-8");
  require(page.body.find("bench-7") != std::string::npos, "the page should name the device");
}

TEST_CASE("the page shows the present, not the past") {
  const TempDir dir;
  const Broker broker;
  Watcher watcher(broker);
  Sentinel sentinel(dir, settings(dir, broker.port()));
  const std::uint16_t port = sentinel.page_port();
  watcher.hear("telemetry", sentinel);
  watcher.hear("telemetry", sentinel);
  auto facts = status(port);
  CHECK_EQ(facts.at("state"), "Online");
  CHECK_EQ(facts.at("green"), "true");
  const int before = std::stoi(facts.at("delivered"));
  require(before >= 1, "the broker has confirmed a reading, so \"delivered\" should be at least 1");
  watcher.hear("telemetry", sentinel);
  watcher.hear("telemetry", sentinel);
  require(std::stoi(status(port).at("delivered")) > before, "\"delivered\" should grow with every confirmed reading");
}

TEST_CASE("everything else gets a clear no, and the device carries on") {
  const TempDir dir;
  Sentinel sentinel(dir, settings(dir, unused_port()));
  const std::uint16_t port = sentinel.page_port();
  CHECK_EQ(ask(port, plain("GET", "/etc/passwd")).status, 404);
  CHECK_EQ(ask(port, plain("PUT", "/nowhere")).status, 404);
  for (const char* target : {"/", "/api/status"}) {
    const nk::HttpResponse no = ask(port, plain("PUT", target));
    CHECK_EQ(no.status, 405);
    require(no.headers.contains("Allow") && no.headers.at("Allow") == "GET", "a 405 must say what is allowed: Allow: GET");
  }
  CHECK_EQ(ask(port, "tell me everything\r\n\r\n").status, 400);
  CHECK_EQ(status(port).at("device"), "bench-7");
}

TEST_MAIN()
