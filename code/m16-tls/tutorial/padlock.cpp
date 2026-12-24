// padlock: is the server at the other end really the one we want? The answer is on the LEDs.
//   padlock HOST [PORT [CA_FILE]]        default: port 443, the authorities of the system
//
// yellow          checking, or waiting until the clock is set
// green           the server has proved who it is, and it answered
// red             the certificate was refused: do not trust this server
// red and yellow  could not check: no network, no answer
//
// The button checks again. Ctrl-C ends.
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <poll.h>
#include <sys/timex.h>

#include <array>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <thread>

#include "nk/bench.hpp"
#include "nk/connect.hpp"
#include "nk/http.hpp"
#include "nk/signals.hpp"
#include "nk/tcp.hpp"

using namespace std::chrono_literals;

struct Free {
  void operator()(SSL_CTX* context) const { ::SSL_CTX_free(context); }
  void operator()(SSL* session) const { ::SSL_free(session); }
};
using Context = std::unique_ptr<SSL_CTX, Free>;
using Session = std::unique_ptr<SSL, Free>;

// The server is not who it says it is. All other trouble is an ordinary exception.
struct Refused : std::runtime_error {
  using std::runtime_error::runtime_error;
};

[[noreturn]] void fail(const std::string& what) {
  const unsigned long code = ::ERR_get_error();
  const char* const reason = code == 0 ? nullptr : ::ERR_reason_error_string(code);
  ::ERR_clear_error();   // an old note must not be blamed on the next call
  throw std::runtime_error(what + ": " + (reason ? reason : "connection lost"));
}

Context make_context(const std::string& ca_file) {
  Context context(::SSL_CTX_new(::TLS_client_method()));
  if (!context) fail("SSL_CTX_new");
  if (::SSL_CTX_set_min_proto_version(context.get(), TLS1_2_VERSION) != 1) fail("TLS version");
  const int trusted =
      ca_file.empty() ? ::SSL_CTX_set_default_verify_paths(context.get())
                      : ::SSL_CTX_load_verify_locations(context.get(), ca_file.c_str(), nullptr);
  if (trusted != 1) fail("authorities " + ca_file);
  ::SSL_CTX_set_verify(context.get(), SSL_VERIFY_PEER, nullptr);
  return context;
}

Session shake_hands(const Context& context, int fd, const std::string& host) {
  Session session(::SSL_new(context.get()));
  if (!session || ::SSL_set_fd(session.get(), fd) != 1) fail("SSL_new");
  if (::SSL_set1_host(session.get(), host.c_str()) != 1) fail("name");
  if (::SSL_set_tlsext_host_name(session.get(), host.c_str()) != 1) fail("SNI");
  if (::SSL_connect(session.get()) == 1) return session;
  const long verdict = ::SSL_get_verify_result(session.get());
  if (verdict == X509_V_OK) fail("handshake");
  ::ERR_clear_error();
  throw Refused(::X509_verify_cert_error_string(verdict));
}

nk::HttpResponse get_page(const Session& session, const std::string& host) {
  const nk::Headers headers{{"Host", host}, {"Connection", "close"}};
  const std::string request = nk::serialize(nk::HttpRequest{"GET", "/", headers, ""});
  std::size_t count = 0;
  if (::SSL_write_ex(session.get(), request.data(), request.size(), &count) != 1) fail("write");

  nk::HttpResponseParser parser;
  std::array<std::uint8_t, 4096> buffer;
  while (true) {
    if (const auto response = parser.next()) return *response;
    if (::SSL_read_ex(session.get(), buffer.data(), buffer.size(), &count) == 1) {
      parser.feed(nk::ByteView(buffer).first(count));
    } else if (::SSL_get_error(session.get(), 0) == SSL_ERROR_ZERO_RETURN) {
      parser.finish();   // a real goodbye. This parser throws if a part is missing.
      if (const auto response = parser.next()) return *response;
      throw nk::ParseError("no answer");
    } else {
      fail("read");      // silence, or a line that was cut
    }
  }
}

void show(nk::Bench& bench, bool red, bool yellow, bool green) {
  bench.red->set(red);
  bench.yellow->set(yellow);
  bench.green->set(green);
}

bool clock_is_set() {
  timex state{};
  if (::adjtimex(&state) < 0) nk::throw_errno("adjtimex");
  return state.maxerror < 16'000'000;   // microseconds; see lesson 4
}

void wait_for_clock() {
  if (clock_is_set()) return;
  std::cout << "the clock is not set yet, waiting" << std::endl;
  const auto start = std::chrono::steady_clock::now();
  while (!clock_is_set()) {
    if (std::chrono::steady_clock::now() - start > 60s) {
      throw std::runtime_error("no time server has set the clock");
    }
    std::this_thread::sleep_for(500ms);
  }
}

void check(nk::Bench& bench, const std::string& host, std::uint16_t port, const std::string& ca_file) {
  show(bench, false, true, false);
  try {
    wait_for_clock();
    const Context context = make_context(ca_file);
    const nk::UniqueFd fd = nk::tcp_connect_timeout(host, port, 5s);
    nk::set_io_timeout(fd.get(), 5s);
    const Session session = shake_hands(context, fd.get(), host);
    std::cout << host << ": " << ::SSL_get_version(session.get()) << ", "
              << ::SSL_get_cipher_name(session.get()) << std::endl;
    const nk::HttpResponse response = get_page(session, host);
    std::cout << "status " << response.status << ", " << response.body.size() << " bytes" << std::endl;
    show(bench, false, false, true);
  } catch (const Refused& problem) {
    std::cout << "REFUSED " << host << ": " << problem.what() << std::endl;
    show(bench, true, false, false);
  } catch (const std::exception& problem) {
    std::cout << "could not check " << host << ": " << problem.what() << std::endl;
    show(bench, true, true, false);
  }
}

int main(int argc, char** argv) {
  if (argc < 2 || argc > 4) {
    std::cerr << "usage: padlock HOST [PORT [CA_FILE]]\n";
    return 2;
  }
  std::signal(SIGPIPE, SIG_IGN);   // OpenSSL uses write(), which has no MSG_NOSIGNAL
  try {
    const std::string host = argv[1];
    const auto port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 443);
    const std::string ca_file = argc > 3 ? argv[3] : "";
    nk::SignalFd signals({SIGINT, SIGTERM});
    nk::Bench bench = nk::open_bench();
    check(bench, host, port, ca_file);

    std::array<pollfd, 2> waiting{{{bench.button->fd(), POLLIN, 0}, {signals.fd(), POLLIN, 0}}};
    while (::poll(waiting.data(), waiting.size(), -1) >= 0) {
      if (signals.read_signal()) break;
      bool pressed = false;
      while (const auto event = bench.button->read_event()) pressed = pressed || event->pressed;
      if (pressed) check(bench, host, port, ca_file);
    }
    show(bench, false, false, false);
  } catch (const std::exception& problem) {
    std::cerr << "padlock: " << problem.what() << "\n";
    return 1;
  }
}
