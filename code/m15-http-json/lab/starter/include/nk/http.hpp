// Lab 15 — TODO 1 to 7 are in this file. Everything else is given.
// M15 — HTTP/1.1 messages: writing them, and parsing them piece by piece as they arrive.
#pragma once
#include <algorithm>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "nk/bytes.hpp"
#include "nk/connect.hpp"
#include "nk/tcp.hpp"

namespace nk {

namespace detail {

// Only the ASCII letters. std::tolower() depends on the language settings of the system.
inline char ascii_lower(char c) {
  return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
}

inline bool equals_ignore_case(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (ascii_lower(a[i]) != ascii_lower(b[i])) return false;
  }
  return true;
}

struct IgnoreCaseLess {
  bool operator()(const std::string& a, const std::string& b) const {
    for (std::size_t i = 0; i < a.size() && i < b.size(); ++i) {
      const auto x = static_cast<unsigned char>(ascii_lower(a[i]));
      const auto y = static_cast<unsigned char>(ascii_lower(b[i]));
      if (x != y) return x < y;
    }
    return a.size() < b.size();
  }
};

}  // namespace detail

// "Content-Length", "content-length" and "CONTENT-LENGTH" are the same header, so the map
// compares its keys without looking at upper and lower case.
using Headers = std::map<std::string, std::string, detail::IgnoreCaseLess>;

// The {} lets you leave fields out, as in HttpResponse{.status = 404}, without a warning.
struct HttpRequest {
  std::string method{};   // GET, POST, ...
  std::string target{};   // the path and the query: /led?color=red
  Headers headers{};
  std::string body{};
};

struct HttpResponse {
  int status = 200;
  Headers headers{};
  std::string body{};
};

namespace detail {

// Hostile input must not be able to fill the memory of a small device.
inline constexpr std::size_t kMaxHead = 16 * 1024;      // start line plus headers
inline constexpr std::size_t kMaxBody = 1024 * 1024;

// The characters that the standard allows in a method or a header name.
inline bool is_token(std::string_view text) {
  constexpr std::string_view symbols = "!#$%&'*+-.^_`|~";
  for (const char c : text) {
    const char l = ascii_lower(c);
    const bool fine = (l >= 'a' && l <= 'z') || (c >= '0' && c <= '9') ||
                      symbols.find(c) != std::string_view::npos;
    if (!fine) return false;
  }
  return !text.empty();
}

// Everything from the space upwards. This excludes CR and LF, which end a line.
inline bool is_printable(std::string_view text) {
  for (const char c : text) {
    const auto byte = static_cast<unsigned char>(c);   // char is signed on a PC, not on the Pi
    if ((byte < 0x20 && c != '\t') || byte == 0x7F) return false;
  }
  return true;
}

// Responses with these codes end after the headers, whatever the headers say.
inline bool never_has_body(int status) { return status < 200 || status == 204 || status == 304; }

inline std::string_view reason_phrase(int status) {   // for humans; programs read the number
  switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 204: return "No Content";
    case 301: return "Moved Permanently";
    case 302: return "Found";
    case 304: return "Not Modified";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 403: return "Forbidden";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 408: return "Request Timeout";
    case 413: return "Content Too Large";
    case 429: return "Too Many Requests";
    case 500: return "Internal Server Error";
    case 503: return "Service Unavailable";
    default: return "Status";
  }
}

// The part that requests and responses have in common.
inline std::string serialize_message(std::string start_line, const Headers& headers,
                                     const std::string& body, bool with_body) {
  std::string out = std::move(start_line) + "\r\n";
  // TODO 1: add one line "Name: value\r\n" for each entry of headers. Skip Content-Length and
  //         Transfer-Encoding, whatever their upper and lower case: we describe the body ourselves,
  //         so that the description is always true. If a name is not a token or a value is not
  //         printable, throw std::invalid_argument.
  //         Then, only if with_body: our own Content-Length line. Then the empty line. Then, only
  //         if with_body, the body.
  (void)headers;     // delete these three lines
  (void)body;
  (void)with_body;
  throw std::logic_error("TODO 1: write headers and body");
}

}  // namespace detail

// Sets Content-Length from the body, and replaces the one in `headers` if there is one. Throws
// std::invalid_argument if a line break or a space is hidden where it does not belong.
inline std::string serialize(const HttpRequest& request) {
  if (!detail::is_token(request.method) || request.target.empty() ||
      !detail::is_printable(request.target) ||
      request.target.find_first_of(" \t") != std::string::npos) {
    throw std::invalid_argument("HTTP: bad method or target");
  }
  return detail::serialize_message(request.method + ' ' + request.target + " HTTP/1.1",
                                   request.headers, request.body, true);
}

inline std::string serialize(const HttpResponse& response) {
  if (response.status < 100 || response.status > 999) {
    throw std::invalid_argument("HTTP: status codes have three digits");
  }
  const std::string code = std::to_string(response.status);
  return detail::serialize_message(
      "HTTP/1.1 " + code + ' ' + std::string(detail::reason_phrase(response.status)),
      response.headers, response.body, !detail::never_has_body(response.status));
}

namespace detail {

// The parser is a small state machine. TCP may deliver a message in any number of pieces, so
// every step takes what it needs from the buffer, or reports "not yet" and is tried again after
// the next feed().
class HttpParser {
 public:
  void feed(ByteView data) {
    buffer_.erase(0, position_);   // drop what is already parsed
    position_ = 0;
    buffer_.append(data.begin(), data.end());
  }

 protected:
  enum class State {
    StartLine,
    Headers,
    Body,          // exactly body_left_ bytes
    ChunkSize,     // a line with the size of the next chunk, in hex
    ChunkData,     // body_left_ bytes
    ChunkEnd,      // the empty line after the chunk
    Trailers,      // optional headers after the last chunk
    UntilClose,    // the body ends when the peer closes the connection
    Done
  };

  virtual ~HttpParser() = default;

  // Called when all headers are there. Returns the state that reads this kind of body.
  virtual State choose_body() = 0;

  // Works as far as the buffer allows. True = start_line_, headers_ and body_ are complete.
  bool advance() {
    while (state_ != State::Done) {
      switch (state_) {
        case State::StartLine: {
          // TODO 3: take a line. Not there yet: return false. Empty: stay in this state (the
          //         standard asks us to skip empty lines here). Otherwise keep it in start_line_
          //         and go on to State::Headers.
          throw std::logic_error("TODO 3: the start line");
        }
        case State::Headers: {
          // TODO 3: take a line. Not there yet: return false. Empty: the headers are complete, and
          //         choose_body() tells you the next state. Otherwise it is a header: add it.
          throw std::logic_error("TODO 3: the headers");
        }
        case State::Body:
        case State::ChunkData:
          if (!take_body()) return false;
          state_ = state_ == State::Body ? State::Done : State::ChunkEnd;
          break;
        case State::ChunkSize: {
          line_bytes_ = 0;            // the limit is for one line here, not for all of them
          const auto line = take_line();
          if (!line) return false;
          body_left_ = parse_size(line->substr(0, line->find(';')), 16);   // ";..." = extensions
          state_ = body_left_ == 0 ? State::Trailers : State::ChunkData;
          break;
        }
        case State::ChunkEnd: {
          const auto line = take_line();
          if (!line) return false;
          if (!line->empty()) throw ParseError("HTTP: chunk is longer than its size");
          state_ = State::ChunkSize;
          break;
        }
        case State::Trailers: {
          const auto line = take_line();
          if (!line) return false;
          if (line->empty()) state_ = State::Done;
          break;
        }
        case State::UntilClose:
          body_left_ = buffer_.size() - position_;
          check_body_limit();
          take_body();
          return false;               // only finish() knows when it is over
        case State::Done:
          break;
      }
    }
    return true;
  }

  // Ready for the next message. Bytes that belong to it may already be in the buffer.
  void restart() {
    state_ = State::StartLine;
    line_bytes_ = 0;
    start_line_.clear();
    headers_.clear();
    body_.clear();
  }

  State body_with_length(const std::string& length) {
    body_left_ = parse_size(length, 10);
    return State::Body;
  }

  State state_ = State::StartLine;
  std::string start_line_;
  Headers headers_;
  std::string body_;
  std::string buffer_;            // received ...
  std::size_t position_ = 0;      // ... and parsed up to here

 private:
  // The next line without its CR LF, or nullopt if its end has not arrived yet.
  std::optional<std::string> take_line() {
    // TODO 2: look for '\n' in buffer_, starting at position_. `length` is the number of bytes
    //         from position_ to the '\n', or to the end of buffer_ if there is no '\n' yet.
    //   a) line_bytes_ + length above kMaxHead: throw ParseError, finished line or not.
    //   b) no '\n' yet: return std::nullopt and change nothing.
    //   c) the byte before the '\n' is not '\r', or there is no byte before it: throw ParseError.
    //         Be strict. If this parser and a proxy in front of it disagree on where a line
    //         ends, an attacker can hide one request inside another ("request smuggling").
    //   d) the line without "\r\n" is not printable: throw ParseError. This finds a stray '\r'.
    //   e) add length + 1 to line_bytes_, move position_ past the '\n', return the line.
    throw std::logic_error("TODO 2: take one line");
  }

  void add_header(const std::string& line) {
    // TODO 5: split at the FIRST ':'. No colon, or a name that is not a token: throw ParseError.
    //         (is_token() also refuses "Name : x" and lines that begin with a space. Both are old
    //         tricks to make two parsers see different headers.)
    //         The value is the rest without spaces and tabs at both ends. It may be empty.
    //         If headers_ has this name already:
    //           Content-Length or Host: the same value again is fine, a different one is a
    //                                   ParseError. Which one counts? There is no safe answer.
    //           any other name:         append ", " and the new value to the old value.
    (void)line;   // delete this line
    throw std::logic_error("TODO 5: store one header");
  }

  // Digits only. A sign, a space or "5, 5" is not a size, and one that does not fit is no size
  // either.
  static std::size_t parse_size(std::string_view text, int base) {
    // TODO 6: use std::from_chars with `base` (10 for Content-Length, 16 for chunks). Throw
    //         ParseError if text is empty, if from_chars reports an error, or if it did not get
    //         to the end of text.
    (void)text;   // delete these two lines
    (void)base;
    throw std::logic_error("TODO 6: read a size");
  }

  void check_body_limit() const {
    // TODO 7a: throw ParseError if body_ plus the body_left_ bytes still to come would be larger
    //          than kMaxBody. Careful: a hostile body_left_ can be so large that the sum
    //          overflows. Compare body_left_ with the room that is left instead.
    throw std::logic_error("TODO 7a: limit the body");
  }

  // Moves body bytes from the buffer to body_. True = all of them have arrived.
  bool take_body() {
    check_body_limit();
    // TODO 7b: take body_left_ bytes, or as many as buffer_ still has after position_ if that is
    //          less. Append them to body_, move position_ past them, and make body_left_ smaller.
    //          Return true if nothing is missing any more.
    throw std::logic_error("TODO 7b: take body bytes");
  }

  std::size_t line_bytes_ = 0;   // counts towards kMaxHead
  std::size_t body_left_ = 0;
};

}  // namespace detail

// For servers. After every feed(), call next() until it returns nullopt: one packet may hold
// several requests. After a ParseError the parser has lost its place in the stream, so answer
// 400 and close the connection.
class HttpRequestParser : private detail::HttpParser {
 public:
  using HttpParser::feed;

  std::optional<HttpRequest> next() {
    if (!advance()) return std::nullopt;
    HttpRequest request;
    const std::size_t first = start_line_.find(' ');
    const std::size_t second = start_line_.find(' ', first + 1);
    request.method = start_line_.substr(0, first);
    request.target = start_line_.substr(first + 1, second - first - 1);
    // HTTP/1.0 clients expect us to close after the answer, HTTP/1.1 clients do not. Say it in
    // the form that a server checks anyway.
    if (start_line_.ends_with("1.0")) headers_.emplace("Connection", "close");
    request.headers = std::move(headers_);
    request.body = std::move(body_);
    restart();
    return request;
  }

 private:
  State choose_body() override {
    check_request_line();
    // TODO 4: with a Transfer-Encoding header: throw ParseError. We could decode chunks. But a
    //         body whose length is given in two ways is the classic way to smuggle a request, and
    //         our clients never need it, so there is less to get wrong.
    //         Without a Content-Length header there is no body: State::Done. Otherwise return
    //         body_with_length(...) with the text of that header.
    throw std::logic_error("TODO 4: has this request a body?");
  }

  // METHOD SP target SP HTTP/1.x
  void check_request_line() const {
    const std::string_view line = start_line_;
    const std::size_t first = line.find(' ');
    const std::size_t last = line.rfind(' ');
    if (first == std::string_view::npos || last <= first + 1) {
      throw ParseError("HTTP: bad request line");
    }
    const std::string_view target = line.substr(first + 1, last - first - 1);
    const std::string_view version = line.substr(last + 1);
    if (!detail::is_token(line.substr(0, first)) ||
        target.find_first_of(" \t") != std::string_view::npos ||
        (version != "HTTP/1.1" && version != "HTTP/1.0")) {
      throw ParseError("HTTP: bad request line");
    }
  }
};

// For clients. Does not know the request, so do not use it for answers to HEAD, which announce a
// body that never comes.
class HttpResponseParser : private detail::HttpParser {
 public:
  using HttpParser::feed;

  std::optional<HttpResponse> next() {
    while (advance()) {
      HttpResponse response{status(), std::move(headers_), std::move(body_)};
      restart();
      // 1xx means "still working on it". The real answer follows.
      if (response.status >= 200) return response;
    }
    return std::nullopt;
  }

  // Tell the parser that the peer has closed the connection, then call next() once more. Old
  // servers mark the end of a body that way. Anywhere else inside a message, it means that a
  // part is missing: ParseError.
  void finish() {
    advance();
    if (state_ == State::UntilClose) {
      state_ = State::Done;
    } else if (state_ != State::Done &&
               (state_ != State::StartLine || position_ < buffer_.size())) {
      throw ParseError("HTTP: connection closed in the middle of a response");
    }
  }

 private:
  State choose_body() override {
    if (detail::never_has_body(status())) return State::Done;
    const auto encoding = headers_.find("Transfer-Encoding");
    const auto length = headers_.find("Content-Length");
    if (encoding != headers_.end()) {
      if (length != headers_.end()) throw ParseError("HTTP: two different body lengths");
      if (!detail::equals_ignore_case(encoding->second, "chunked")) {
        throw ParseError("HTTP: unknown Transfer-Encoding");
      }
      return State::ChunkSize;
    }
    return length == headers_.end() ? State::UntilClose : body_with_length(length->second);
  }

  // HTTP/1.x SP three digits, then a space and a text that may be missing
  int status() const {
    const std::string_view line = start_line_;
    int code = 0;
    if (line.starts_with("HTTP/1.") && line.size() >= 12 && line[8] == ' ' &&
        (line.size() == 12 || line[12] == ' ')) {
      const char* end = line.data() + 12;
      const auto result = std::from_chars(line.data() + 9, end, code);
      if (result.ec == std::errc{} && result.ptr == end && code >= 100) return code;
    }
    throw ParseError("HTTP: bad status line");
  }
};

// http://host:port/path?query, split into its parts. Only http and https.
struct Url {
  std::string scheme;       // in lower case
  std::string host;         // an IPv6 address comes without its [brackets]
  std::uint16_t port = 0;   // 80 for http and 443 for https, unless the URL says otherwise
  std::string path;         // with the query, without the #fragment, and never empty

  static std::optional<Url> parse(std::string_view text) {
    // Spaces and control characters could end up in our request, so refuse them right here.
    if (!detail::is_printable(text) || text.find_first_of(" \t") != std::string_view::npos) {
      return std::nullopt;
    }
    text = text.substr(0, text.find('#'));   // the fragment is only for the browser

    Url url;
    const std::size_t scheme_end = text.find("://");
    if (scheme_end == std::string_view::npos) return std::nullopt;
    for (const char c : text.substr(0, scheme_end)) url.scheme += detail::ascii_lower(c);
    if (url.scheme != "http" && url.scheme != "https") return std::nullopt;
    url.port = url.scheme == "https" ? 443 : 80;
    text.remove_prefix(scheme_end + 3);

    const std::size_t host_end = std::min(text.find_first_of("/?"), text.size());
    std::string_view authority = text.substr(0, host_end);   // host, or host:port
    url.path = text.substr(host_end);
    if (!url.path.starts_with('/')) url.path.insert(0, "/");

    // http://good.example@evil.example/ goes to evil.example. We have no use for that form.
    if (authority.find('@') != std::string_view::npos) return std::nullopt;

    if (authority.starts_with('[')) {        // [::1]:8080 — the colons are part of the address
      const std::size_t bracket = authority.find(']');
      if (bracket == std::string_view::npos) return std::nullopt;
      url.host = authority.substr(1, bracket - 1);
      authority.remove_prefix(bracket + 1);
    } else {
      const std::size_t colon = std::min(authority.find(':'), authority.size());
      url.host = authority.substr(0, colon);
      authority.remove_prefix(colon);
    }
    if (url.host.empty()) return std::nullopt;

    if (!authority.empty()) {                // what is left must be :port
      const char* end = authority.data() + authority.size();
      const auto result = std::from_chars(authority.data() + 1, end, url.port);
      if (authority[0] != ':' || result.ec != std::errc{} || result.ptr != end || url.port == 0) {
        return std::nullopt;
      }
    }
    return url;
  }
};

// Fetches one page over plain HTTP. `timeout` is for the whole exchange: a server that sends one
// byte per second must not keep us busy for ever. Throws std::system_error (ETIMEDOUT when the
// time is up) or ParseError. Redirects are not followed; you get the 301 and can decide.
inline HttpResponse http_get(const Url& url, std::chrono::milliseconds timeout) {
  if (url.scheme != "http") throw std::invalid_argument("http_get: only http:// URLs");
  const auto deadline = detail::Clock::now() + timeout;
  const UniqueFd fd = tcp_connect_timeout(url.host, url.port, timeout);

  // One server often holds many sites. The Host header says which one we want.
  std::string host = url.host.find(':') == std::string::npos ? url.host : '[' + url.host + ']';
  if (url.port != 80) host += ':' + std::to_string(url.port);
  const Headers headers{{"Host", host}, {"Connection", "close"}};
  send_all(fd.get(), as_bytes(serialize(HttpRequest{"GET", url.path, headers, ""})));

  HttpResponseParser parser;
  std::uint8_t buffer[4096];
  while (true) {
    if (!detail::wait_ready(fd.get(), POLLIN, deadline)) {
      errno = ETIMEDOUT;
      throw_errno("GET " + url.host + url.path);
    }
    const std::size_t count = recv_some(fd.get(), buffer);
    if (count > 0) parser.feed(ByteView(buffer, count));
    else parser.finish();
    if (auto response = parser.next()) return *response;
    if (count == 0) throw ParseError("HTTP: server closed without an answer");
  }
}

}  // namespace nk
