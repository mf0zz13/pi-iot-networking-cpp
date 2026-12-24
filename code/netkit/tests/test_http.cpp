#include "nk/http.hpp"

#include <functional>
#include <thread>

#include "nk/tcp_server.hpp"
#include "nktest.hpp"
using namespace std::chrono_literals;
using nk::HttpRequestParser;
using nk::HttpResponseParser;
using nk::ParseError;
using nk::Url;

namespace {
std::optional<nk::HttpRequest> request(std::string_view text) {
  HttpRequestParser parser;
  parser.feed(nk::as_bytes(text));
  return parser.next();
}
std::optional<nk::HttpResponse> response(std::string_view text, bool closed = false) {
  HttpResponseParser parser;
  parser.feed(nk::as_bytes(text));
  if (closed) parser.finish();
  return parser.next();
}
void refuse_request(const std::string& text) {
  try {
    request(text);
  } catch (const ParseError&) {
    return;
  }
  throw nktest::Failure{"accepted: " + text.substr(0, 200)};
}
void refuse_response(const std::string& text, bool closed = false) {
  try {
    response(text, closed);
  } catch (const ParseError&) {
    return;
  }
  throw nktest::Failure{"accepted: " + text.substr(0, 200)};
}
// A server for one client. `answer` gets the connected socket.
struct Server {
  nk::UniqueFd listener = nk::tcp_listen(0);
  std::jthread thread;
  explicit Server(std::function<void(int)> answer)
      : thread([this, answer = std::move(answer)] {
          const auto client = nk::tcp_accept(listener.get());
          try { answer(client.fd.get()); } catch (const std::system_error&) {}
        }) {}
  Url url(const std::string& path = "/") const {
    return *Url::parse("http://127.0.0.1:" + std::to_string(nk::local_port(listener.get())) + path);
  }
};
std::string read_head(int fd) {
  std::string text;
  std::uint8_t buffer[512];
  while (text.find("\r\n\r\n") == std::string::npos) {
    text += nk::to_text(nk::ByteView(buffer, nk::recv_some(fd, buffer)));
  }
  return text;
}
}  // namespace

TEST_CASE("serialize a request") {
  const nk::HttpRequest r{"POST", "/led", {{"Host", "pi"}, {"content-length", "999"}}, "on"};
  CHECK_EQ(nk::serialize(r), "POST /led HTTP/1.1\r\nHost: pi\r\nContent-Length: 2\r\n\r\non");
}

TEST_CASE("serialize a response") {
  CHECK_EQ(nk::serialize(nk::HttpResponse{200, {}, "hi"}),
           "HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\nhi");
  CHECK_EQ(nk::serialize(nk::HttpResponse{404, {}, ""}),
           "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n\r\n");
  CHECK_EQ(nk::serialize(nk::HttpResponse{204, {}, "no"}), "HTTP/1.1 204 No Content\r\n\r\n");
}

TEST_CASE("serialize refuses hidden line breaks") {
  using nk::serialize;
  CHECK_THROWS(serialize(nk::HttpResponse{200, {{"X", "a\r\nSet-Cookie: b"}}, ""}), std::invalid_argument);
  CHECK_THROWS(serialize(nk::HttpResponse{200, {{"X\r\nY", "a"}}, ""}), std::invalid_argument);
  CHECK_THROWS(serialize(nk::HttpResponse{20, {}, ""}), std::invalid_argument);
  CHECK_THROWS(serialize(nk::HttpRequest{"GET", "/ HTTP/1.1\r\nX: y", {}, ""}), std::invalid_argument);
  CHECK_THROWS(serialize(nk::HttpRequest{"GET", "/a b", {}, ""}), std::invalid_argument);
  CHECK_THROWS(serialize(nk::HttpRequest{"", "/", {}, ""}), std::invalid_argument);
}

TEST_CASE("parse a request; header names ignore case, values are trimmed") {
  const auto r = request("GET /temp?unit=c HTTP/1.1\r\nHost: pi\r\naccept:  \t text/html \t\r\nX-Empty:\r\n\r\n");
  CHECK(r.has_value());
  CHECK_EQ(r->method, "GET");
  CHECK_EQ(r->target, "/temp?unit=c");
  CHECK_EQ(r->headers.at("ACCEPT"), "text/html");
  CHECK_EQ(r->headers.at("x-empty"), "");
  CHECK_EQ(r->body, "");
}

TEST_CASE("a message may arrive in any pieces, and several at once") {
  const std::string text =
      "\r\nPOST /a HTTP/1.1\r\nContent-Length: 5\r\n\r\nhello"
      "GET /b HTTP/1.1\r\n\r\n"
      "POST /c HTTP/1.1\r\nContent-Length: 0\r\n\r\n";
  for (std::size_t step = 1; step <= text.size(); ++step) {
    HttpRequestParser parser;
    std::string seen;
    for (std::size_t at = 0; at < text.size(); at += step) {
      parser.feed(nk::as_bytes(std::string_view(text).substr(at, step)));
      while (const auto r = parser.next()) seen += r->target + '=' + r->body + ';';
    }
    CHECK_EQ(seen, "/a=hello;/b=;/c=;");
  }
}

TEST_CASE("HTTP/1.0 clients get Connection: close, unless they said something") {
  CHECK(request("GET / HTTP/1.0\r\n\r\n")->headers.at("Connection") == "close");
  CHECK(request("GET / HTTP/1.0\r\nconnection: keep-alive\r\n\r\n")->headers.at("Connection") == "keep-alive");
  CHECK(request("GET / HTTP/1.1\r\n\r\n")->headers.count("Connection") == 0u);
}

TEST_CASE("repeated headers become a list") {
  const auto r = request("GET / HTTP/1.1\r\nA: 1\r\na: 2\r\nContent-Length: 0\r\nContent-Length: 0\r\n\r\n");
  CHECK_EQ(r->headers.at("A"), "1, 2");
  CHECK_EQ(r->headers.at("Content-Length"), "0");
}

TEST_CASE("bad request lines are refused") {
  for (const char* line : {"GET", "GET /", "GET / HTTP/2", "GET / HTTP/1.12", "GET  / HTTP/1.1", "GET /  HTTP/1.1",
                           "GET /a b HTTP/1.1", " GET / HTTP/1.1", "GET / http/1.1", "G(T / HTTP/1.1",
                           "GET /\tx HTTP/1.1", "GET  HTTP/1.1"}) {
    refuse_request(std::string(line) + "\r\n\r\n");
  }
}

TEST_CASE("bad header lines are refused") {
  for (const char* line : {"no colon", ": empty name", "Host : pi", " folded", "A B: c", "X: a\rb", "X: \x01",
                           "Host: a\r\nHost: b"}) {
    refuse_request("GET / HTTP/1.1\r\n" + std::string(line) + "\r\n\r\n");
  }
  refuse_request("GET / HTTP/1.1\nHost: pi\n\n");                       // LF without CR
  refuse_request("GET / HTTP/1.1\r\nX: a\nContent-Length: 5\r\n\r\n");
  refuse_request(std::string("GET / HTTP/1.1\r\nX: a\0b\r\n\r\n", 26));
}

TEST_CASE("every way to be unclear about the body length is refused") {
  for (const char* line :
       {"Content-Length: 5\r\nContent-Length: 6", "Content-Length: 5\r\ncontent-length: 5, 5", "Content-Length: 5, 5",
        "Content-Length: -1", "Content-Length: +5", "Content-Length: 5x", "Content-Length: 0x5", "Content-Length:",
        "Content-Length: 99999999999999999999999", "Transfer-Encoding: chunked",
        "Content-Length: 5\r\nTransfer-Encoding: chunked", "transfer-encoding: xchunked"}) {
    refuse_request("POST / HTTP/1.1\r\n" + std::string(line) + "\r\n\r\nhello");
  }
}

TEST_CASE("limits: 16 KiB of headers, 1 MiB of body") {
  const std::string start = "GET / HTTP/1.1\r\nX: ";
  CHECK(request(start + std::string(16'000, 'a') + "\r\n\r\n").has_value());
  refuse_request(start + std::string(17'000, 'a') + "\r\n\r\n");
  refuse_request(std::string(17'000, 'a'));   // no end of line in sight
  std::string many = "GET / HTTP/1.1\r\n";
  for (int i = 0; i < 2000; ++i) many += "X" + std::to_string(i) + ": y\r\n";
  refuse_request(many);
  CHECK(!request("POST / HTTP/1.1\r\nContent-Length: 1048576\r\n\r\n"));
  refuse_request("POST / HTTP/1.1\r\nContent-Length: 1048577\r\n\r\n");
  const std::string body(1048576, 'b');
  CHECK(request("POST / HTTP/1.1\r\nContent-Length: 1048576\r\n\r\n" + body)->body == body);
}

TEST_CASE("parse a response with Content-Length") {
  const auto r = response("HTTP/1.1 404 Not Found\r\nContent-Length: 4\r\n\r\ngone");
  CHECK_EQ(r->status, 404);
  CHECK_EQ(r->body, "gone");
  CHECK(response("HTTP/1.1 200\r\nContent-Length: 0\r\n\r\n")->status == 200);
  CHECK(!response("HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\ngon"));
}

TEST_CASE("decode a chunked response, in any pieces") {
  const std::string text =
      "HTTP/1.1 200 OK\r\nTransfer-Encoding: Chunked\r\n\r\n"
      "5\r\nhello\r\n00A;name=x\r\n, world 12\r\n0\r\nTrailer: x\r\n\r\n"
      "HTTP/1.1 204 No Content\r\n\r\n";
  for (std::size_t step = 1; step <= text.size(); ++step) {
    HttpResponseParser parser;
    std::string seen;
    for (std::size_t at = 0; at < text.size(); at += step) {
      parser.feed(nk::as_bytes(std::string_view(text).substr(at, step)));
      while (const auto r = parser.next()) seen += std::to_string(r->status) + '=' + r->body + ';';
    }
    CHECK_EQ(seen, "200=hello, world 12;204=;");
  }
}

TEST_CASE("bad chunks are refused") {
  const std::string head = "HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n";
  for (const char* body : {"x\r\n", "\r\n", "-1\r\n", "0x5\r\n", "5\r\nhelloo\r\n", "5\nhello\r\n",
                           "FFFFFFFFFFFFFFFFFF\r\n", "100001\r\n", "5\r\nhello\r\nFFFFF\r\n"}) {
    refuse_response(head + body);
  }
  refuse_response("HTTP/1.1 200 OK\r\nTransfer-Encoding: gzip, chunked\r\n\r\n");
  refuse_response("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\nContent-Length: 5\r\n\r\n");
}

TEST_CASE("a body that ends when the connection closes") {
  const std::string text = "HTTP/1.0 200 OK\r\n\r\nall of it";
  CHECK(!response(text));
  CHECK(response(text, true)->body == "all of it");
  refuse_response("HTTP/1.0 200 OK\r\n\r\n" + std::string(1048577, 'x'));
}

TEST_CASE("finish in the middle of a message is an error, between messages it is not") {
  refuse_response("HTTP/1.1 200 OK\r\nContent-Length: 4\r\n\r\ngon", true);
  refuse_response("HTTP/1.1 200 OK\r\n", true);
  refuse_response("HTT", true);
  refuse_response("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nhello\r\n", true);
  CHECK(!response("", true));
  CHECK(response("HTTP/1.1 200 OK\r\nContent-Length: 1\r\n\r\nx", true)->body == "x");
}

TEST_CASE("1xx answers are skipped, 304 has no body") {
  CHECK(response("HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 201 Created\r\nContent-Length: 0\r\n\r\n")->status == 201);
  CHECK(response("HTTP/1.1 304 Not Modified\r\nContent-Length: 500\r\n\r\n")->status == 304);
}

TEST_CASE("bad status lines are refused") {
  for (const char* line : {"HTTP/1.1 20 OK", "HTTP/1.1 2000 OK", "HTTP/1.1 abc OK", "HTTP/2 200 OK", "ICY 200 OK",
                           "HTTP/1.1  200", "HTTP/1.1 -20 x", "HTTP/1.1 099 x"}) {
    refuse_response(std::string(line) + "\r\nContent-Length: 0\r\n\r\n");
  }
}

TEST_CASE("URLs") {
  const auto simple = Url::parse("HTTP://example.com");
  CHECK_EQ(simple->scheme, "http");
  CHECK_EQ(simple->host, "example.com");
  CHECK_EQ(simple->port, 80);
  CHECK_EQ(simple->path, "/");
  const auto full = Url::parse("https://pi.local:8443/a/b?x=1:2@3#top");
  CHECK_EQ(full->port, 8443);
  CHECK_EQ(full->path, "/a/b?x=1:2@3");
  CHECK(Url::parse("https://a/")->port == 443);
  CHECK(Url::parse("http://a?q=1")->path == "/?q=1");
  const auto v6 = Url::parse("http://[::1]:8080/x");
  CHECK_EQ(v6->host, "::1");
  CHECK_EQ(v6->port, 8080);
  for (const char* bad : {"", "example.com", "ftp://a/", "http://", "http:///x", "http://:80/", "http://a:/", "http://a:0/",
                          "http://a:65536/", "http://a:80x/", "http://a:+80/", "http://good@evil/", "http://[::1/",
                          "http://[::1]x/", "http://a/b c", "http://a/\r\nX: y", "http://::1/"}) {
    if (Url::parse(bad)) throw nktest::Failure{std::string("accepted: ") + bad};
  }
}

TEST_CASE("http_get speaks to a real server") {
  std::string seen;
  {
    const Server server([&](int fd) {
      seen = read_head(fd);
      nk::send_all(fd, nk::as_bytes(nk::serialize(nk::HttpResponse{200, {{"X", "y"}}, "21.5"})));
    });
    const auto r = nk::http_get(server.url("/temp"), 2s);
    CHECK_EQ(r.status, 200);
    CHECK_EQ(r.body, "21.5");
    CHECK_EQ(r.headers.at("x"), "y");
  }
  CHECK(seen.starts_with("GET /temp HTTP/1.1\r\n"));
  CHECK(seen.find("\r\nHost: 127.0.0.1:") != std::string::npos);
}

TEST_CASE("http_get reads until close, and notices an empty answer") {
  const Server old_style([](int fd) { read_head(fd); nk::send_all(fd, nk::as_bytes("HTTP/1.0 200 OK\r\n\r\nold")); });
  CHECK(nk::http_get(old_style.url(), 2s).body == "old");
  const Server rude([](int fd) { read_head(fd); });
  CHECK_THROWS(nk::http_get(rude.url(), 2s), ParseError);
}

TEST_CASE("the time limit covers the whole exchange, also against a dripping server") {
  const Server drip([](int fd) {
    read_head(fd);
    for (int i = 0; i < 40; ++i) {
      nk::send_all(fd, nk::as_bytes("H"));
      std::this_thread::sleep_for(50ms);
    }
  });
  const auto start = std::chrono::steady_clock::now();
  try {
    nk::http_get(drip.url(), 300ms);
    CHECK(false);
  } catch (const std::system_error& e) {
    CHECK_EQ(e.code().value(), ETIMEDOUT);
  }
  CHECK(std::chrono::steady_clock::now() - start < 1s);
}

TEST_CASE("http_get refuses https instead of silently using plain text") {
  CHECK_THROWS(nk::http_get(*Url::parse("https://localhost/"), 1s), std::invalid_argument);
}

TEST_MAIN()
