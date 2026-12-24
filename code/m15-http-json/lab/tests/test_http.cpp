// Tests for your nk/http.hpp. The names start with the TODO that you need for them.
#include <chrono>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

#include "nk/http.hpp"
#include "nk/tcp_server.hpp"
#include "nktest.hpp"

using namespace std::chrono_literals;
using nk::HttpRequest;
using nk::HttpRequestParser;
using nk::HttpResponse;
using nk::HttpResponseParser;
using nk::ParseError;

// ---- helpers ---------------------------------------------------------------------------------

static void expect(bool ok, const std::string& hint) {
  if (!ok) throw nktest::Failure{hint};
}

// Line ends become visible, and long text is cut.
static std::string visible(std::string_view text) {
  std::string out;
  for (const char c : text.substr(0, 160)) {
    if (c == '\r') out += "\\r";
    else if (c == '\n') out += "\\n";
    else out += c;
  }
  return '"' + out + (text.size() > 160 ? "..." : "") + '"';
}

static void expect_text(const std::string& got, const std::string& wanted) {
  expect(got == wanted, "got      " + visible(got) + "\n        expected " + visible(wanted));
}

static std::optional<HttpRequest> parse(std::string_view text) {
  HttpRequestParser parser;
  parser.feed(nk::as_bytes(text));
  return parser.next();
}

static HttpRequest complete(std::string_view text) {
  const auto request = parse(text);
  expect(request.has_value(), "this request is complete, but next() returned nullopt: " + visible(text));
  return *request;
}

static void expect_waiting(std::string_view text) {
  expect(!parse(text), "this request is not complete yet, but next() returned one: " + visible(text));
}

template <class Parser>
static void expect_refused_by(std::string_view text, const std::string& why) {
  Parser parser;
  parser.feed(nk::as_bytes(text));
  bool complete = false;
  try {
    complete = parser.next().has_value();
  } catch (const ParseError&) {
    return;
  }
  throw nktest::Failure{why + ": expected ParseError, but next() " +
                        (complete ? "accepted " : "returned nullopt (it waits for more) for ") + visible(text)};
}
static void expect_refused(std::string_view text, const std::string& why) {
  expect_refused_by<HttpRequestParser>(text, why);
}

// ---- TODO 1: serialize -----------------------------------------------------------------------

TEST_CASE("TODO 1: a request and a response, byte for byte") {
  expect_text(nk::serialize(HttpRequest{"GET", "/", {{"Host", "pi"}, {"Accept", "text/plain"}}, ""}),
              "GET / HTTP/1.1\r\nAccept: text/plain\r\nHost: pi\r\nContent-Length: 0\r\n\r\n");
  expect_text(nk::serialize(HttpResponse{200, {{"Content-Type", "text/plain"}}, "21.5"}),
              "HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nContent-Length: 4\r\n\r\n21.5");
}

TEST_CASE("TODO 1: our Content-Length replaces whatever the caller put there") {
  expect_text(nk::serialize(HttpRequest{"PUT", "/led", {{"content-length", "999"}, {"Transfer-Encoding", "chunked"}}, "on"}),
              "PUT /led HTTP/1.1\r\nContent-Length: 2\r\n\r\non");
}

TEST_CASE("TODO 1: a 204 answer has no Content-Length and no body") {
  expect_text(nk::serialize(HttpResponse{204, {{"X-A", "b"}}, "ignored"}), "HTTP/1.1 204 No Content\r\nX-A: b\r\n\r\n");
}

TEST_CASE("TODO 1: a line end hidden in a header is refused") {
  CHECK_THROWS(nk::serialize(HttpResponse{200, {{"X-Name", "a\r\nSet-Cookie: b"}}, ""}), std::invalid_argument);
  CHECK_THROWS(nk::serialize(HttpResponse{200, {{"X-Name\r\nX-Other", "a"}}, ""}), std::invalid_argument);
  CHECK_THROWS(nk::serialize(HttpResponse{200, {{"X Name", "a"}}, ""}), std::invalid_argument);
}

// ---- TODO 2 and 3: lines ---------------------------------------------------------------------

TEST_CASE("TODO 2+3: an unfinished message means nullopt, not an error") {
  expect_waiting("");
  expect_waiting("G");
  expect_waiting("GET / HTTP/1.1\r");
  expect_waiting("GET / HTTP/1.1\r\n");
}

TEST_CASE("TODO 2+3: lines must end with \\r\\n, and hold no other control characters") {
  expect_refused("GET / HTTP/1.1\n\n", "a line that ends with \\n alone");
  expect_refused("\n", "an empty line that ends with \\n alone");
  expect_refused("GET /\rx HTTP/1.1\r\n\r\n", "a \\r in the middle of a line");
  expect_refused(std::string("GET /\0 HTTP/1.1\r\n\r\n", 19), "a zero byte in a line");
}

TEST_CASE("TODO 2+3: more than 16 KiB without a line end is refused at once") {
  expect_waiting(std::string(16'000, 'a'));
  expect_refused(std::string(17'000, 'a'), "17,000 bytes and no end of line in sight");
}

// ---- TODO 4: the first complete requests -----------------------------------------------------

TEST_CASE("TODO 4: a request without headers and body") {
  const HttpRequest r = complete("GET /temp?unit=c HTTP/1.1\r\n\r\n");
  CHECK_EQ(r.method, "GET");
  CHECK_EQ(r.target, "/temp?unit=c");
  CHECK_EQ(r.headers.size(), 0u);
  CHECK_EQ(r.body, "");
}

TEST_CASE("TODO 4: empty lines before the request are skipped") {
  CHECK_EQ(complete("\r\n\r\nGET /a HTTP/1.1\r\n\r\n").target, "/a");
}

TEST_CASE("TODO 4: bad request lines are refused (check_request_line is given)") {
  for (const std::string line : {"GET", "GET /", "GET / HTTP/2", "GET  / HTTP/1.1", "GET /a b HTTP/1.1"}) {
    expect_refused(line + "\r\n\r\n", "bad request line");
  }
}

// ---- TODO 5: headers -------------------------------------------------------------------------

TEST_CASE("TODO 5: names ignore upper and lower case, values are trimmed") {
  const HttpRequest r = complete("GET / HTTP/1.1\r\nHost: pi:8080\r\naccept:  \t text/html  \t\r\nX-Empty:\r\nX-Space:   \r\n\r\n");
  CHECK_EQ(r.headers.size(), 4u);
  CHECK_EQ(r.headers.at("host"), "pi:8080");   // only the first colon separates
  CHECK_EQ(r.headers.at("ACCEPT"), "text/html");
  CHECK_EQ(r.headers.at("x-empty"), "");
  CHECK_EQ(r.headers.at("x-space"), "");
}

TEST_CASE("TODO 5: a repeated header becomes a list; Host and Content-Length may not differ") {
  CHECK_EQ(complete("GET / HTTP/1.1\r\nA: 1\r\na: 2\r\nA: 3\r\n\r\n").headers.at("A"), "1, 2, 3");
  CHECK_EQ(complete("GET / HTTP/1.1\r\nHost: a\r\nHost: a\r\n\r\n").headers.at("Host"), "a");
  expect_refused("GET / HTTP/1.1\r\nHost: a\r\nHost: b\r\n\r\n", "two different Host headers");
  expect_refused("POST / HTTP/1.1\r\nContent-Length: 5\r\ncontent-length: 6\r\n\r\nhello", "two different lengths");
}

TEST_CASE("TODO 5: bad header lines are refused") {
  for (const std::string line : {"no colon", ": no name", "Host : pi", " Host: pi", "A B: c"}) {
    expect_refused("GET / HTTP/1.1\r\n" + line + "\r\n\r\n", "bad header line");
  }
}

TEST_CASE("TODO 5: all headers together have a limit of 16 KiB") {
  std::string few = "GET / HTTP/1.1\r\n";
  for (int i = 0; i < 1000; ++i) few += "X" + std::to_string(i) + ": y\r\n";       // about 9 KB
  complete(few + "\r\n");
  std::string many = few;
  for (int i = 1000; i < 2000; ++i) many += "X" + std::to_string(i) + ": y\r\n";   // about 19 KB
  expect_refused(many, "19 KB of short header lines (is line_bytes_ counting?)");
}

// ---- TODO 6 and 7: bodies --------------------------------------------------------------------

TEST_CASE("TODO 6: only digits are a Content-Length") {
  for (const std::string value : {"", "-1", "+5", "5x", "0x5", "5, 5", "99999999999999999999999"}) {
    expect_refused("POST / HTTP/1.1\r\nContent-Length: " + value + "\r\n\r\nhello", "bad Content-Length");
  }
}

TEST_CASE("TODO 4+5: any Transfer-Encoding in a request is refused") {
  expect_refused("POST / HTTP/1.1\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n", "chunked request");
  expect_refused("POST / HTTP/1.1\r\nContent-Length: 5\r\ntransfer-encoding: x\r\n\r\nhello", "two kinds of length");
}

TEST_CASE("TODO 7: the body has exactly Content-Length bytes") {
  CHECK_EQ(complete("PUT /a HTTP/1.1\r\nContent-Length: 5\r\n\r\nhelloGET").body, "hello");
  CHECK_EQ(complete("PUT /a HTTP/1.1\r\nContent-Length: 0\r\n\r\n").body, "");
  expect_waiting("PUT /a HTTP/1.1\r\nContent-Length: 5\r\n\r\nhell");
  CHECK_EQ(complete("PUT /a HTTP/1.1\r\nContent-Length: 4\r\n\r\n\r\n\r\n").body, "\r\n\r\n");
}

TEST_CASE("TODO 7: 1 MiB of body is allowed, one byte more is refused before it arrives") {
  const std::string head = "PUT /a HTTP/1.1\r\nContent-Length: ";
  const std::string body(1048576, 'b');
  CHECK_EQ(complete(head + "1048576\r\n\r\n" + body).body.size(), body.size());
  expect_refused(head + "1048577\r\n\r\n", "a body of 1 MiB plus 1");
  expect_refused(head + "18446744073709551615\r\n\r\n", "the largest 64-bit number");
}

// ---- everything together ---------------------------------------------------------------------

TEST_CASE("TODO 2-7: three requests, cut into pieces of every size") {
  const std::string text =
      "\r\nPOST /a HTTP/1.1\r\nHost: pi\r\nContent-Length: 5\r\n\r\nhello"
      "GET /b HTTP/1.1\r\n\r\n"
      "PUT /c HTTP/1.1\r\nContent-Length: 1\r\n\r\n!";
  for (std::size_t step = 1; step <= text.size(); ++step) {
    HttpRequestParser parser;
    std::string seen;
    int count = 0;
    for (std::size_t at = 0; at < text.size(); at += step) {
      parser.feed(nk::as_bytes(std::string_view(text).substr(at, step)));
      while (const auto r = parser.next()) {
        expect(++count <= 3, "more requests came out than went in. Does position_ move past what you used?");
        seen += r->method + r->target + '=' + r->body + ';';
      }
    }
    expect(seen == "POST/a=hello;GET/b=;PUT/c=!;", "in pieces of " + std::to_string(step) + " bytes: got " +
                                                       visible(seen) + ", expected \"POST/a=hello;GET/b=;PUT/c=!;\"");
  }
}

TEST_CASE("TODO 2-7: the given response parser works on top of your functions") {
  HttpResponseParser parser;
  parser.feed(nk::as_bytes("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\na\r\n, world 12\r\n0\r\n\r\n"
                           "HTTP/1.1 404 Not Found\r\nContent-Length: 4\r\n\r\ngone"));
  const auto first = parser.next();
  CHECK(first.has_value());
  CHECK_EQ(first->body, "hello, world 12");
  const auto second = parser.next();
  CHECK(second.has_value());
  CHECK_EQ(second->status, 404);
  CHECK_EQ(second->body, "gone");
  const std::string chunked = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
  expect_refused_by<HttpResponseParser>(chunked + "100001\r\n", "a chunk of more than 1 MiB");
  expect_refused_by<HttpResponseParser>(chunked + "5\r\nhello\r\nFFFFF\r\n", "chunks that together exceed 1 MiB");
  expect_refused_by<HttpResponseParser>(chunked + "5\r\nhello\r\nFFFFFFFFFFFFFFFE\r\n",
                                        "5 bytes, then a chunk so large that adding 5 overflows");
}

TEST_CASE("TODO 1-7: http_get fetches a page from a real server") {
  const nk::UniqueFd listener = nk::tcp_listen(0);
  std::string seen;
  std::string trouble;
  {
    const std::jthread server([&] {
      try {
        const auto client = nk::tcp_accept(listener.get());
        nk::set_io_timeout(client.fd.get(), 5s);
        std::uint8_t buffer[512];
        while (seen.find("\r\n\r\n") == std::string::npos) {
          const std::size_t count = nk::recv_some(client.fd.get(), buffer);
          if (count == 0) return;
          seen += nk::to_text(nk::ByteView(buffer, count));
        }
        nk::send_all(client.fd.get(), nk::as_bytes("HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\n21.5"));
      } catch (const std::exception& e) {
        trouble = e.what();
      }
    });
    const auto url = nk::Url::parse("http://127.0.0.1:" + std::to_string(nk::local_port(listener.get())) + "/temp");
    CHECK_EQ(nk::http_get(url.value(), 3s).body, "21.5");
  }
  CHECK_EQ(trouble, "");
  expect(seen.starts_with("GET /temp HTTP/1.1\r\n"), "the server received " + visible(seen));
}

TEST_MAIN()
