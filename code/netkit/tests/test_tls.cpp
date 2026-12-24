#include "nk/tls.hpp"

#include <array>
#include <future>
#include <thread>

#include "nk/connect.hpp"
#include "nk/tcp_server.hpp"
#include "nktest.hpp"
#include "process.hpp"
using namespace std::chrono_literals;
using nk::TlsContext;
using nk::TlsError;
using nk::TlsStream;
using StreamPtr = std::unique_ptr<TlsStream>;

namespace {
std::string cert(const std::string& name) {
  static const nktest::TempDir dir;
  static const bool made = (nktest::make_test_certs(dir), true);
  (void)made;
  return dir.file(name);
}
TlsContext server_context(const std::string& name = "server") {
  return TlsContext::server(cert(name + ".pem"), cert(name + ".key"));
}

struct Sockets {
  nk::UniqueFd client, server;
  Sockets() {
    const auto listener = nk::tcp_listen(0);
    client = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
    server = nk::tcp_accept(listener.get()).fd;
    nk::set_io_timeout(client.get(), 5s);
    nk::set_io_timeout(server.get(), 5s);
  }
};
struct Pair { StreamPtr client, server; };

// Both sides must do their half of the handshake at the same time, so one gets a thread.
Pair connect(const TlsContext& client, const TlsContext& server, const std::string& host = "localhost") {
  Sockets sockets;
  auto accepted = std::async(std::launch::async, [&]() -> StreamPtr {
    try {
      return TlsStream::accept(server, std::move(sockets.server));
    } catch (const std::runtime_error&) {
      return nullptr;
    }
  });
  Pair pair;
  pair.client = TlsStream::connect(client, std::move(sockets.client), host);
  pair.server = accepted.get();
  return pair;
}
std::string connect_error(const TlsContext& client, const TlsContext& server, const std::string& host = "localhost") {
  try {
    connect(client, server, host);
  } catch (const TlsError& e) {
    return e.what();
  }
  return "(connected)";
}
bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

std::array<std::uint8_t, 64 * 1024> buffer;
std::string read(TlsStream& stream) { return nk::to_text(nk::ByteView(buffer).first(stream.read_some(buffer))); }
}  // namespace

TEST_CASE("a name, an IPv4 address, and data in both directions") {
  const auto client = TlsContext::client(cert("ca.pem"));
  const auto server = server_context();
  for (const char* host : {"localhost", "127.0.0.1"}) {
    Pair pair = connect(client, server, host);
    pair.client->write_all(nk::as_bytes("hello"));
    CHECK_EQ(read(*pair.server), "hello");
    pair.server->write_all(nk::as_bytes("welcome"));
    CHECK_EQ(read(*pair.client), "welcome");
    CHECK_EQ(pair.client->peer_common_name(), "localhost");
    CHECK_EQ(pair.server->peer_common_name(), "");
  }
}

TEST_CASE("bad certificates are refused, and the message says why") {
  const auto client = TlsContext::client(cert("ca.pem"));
  const auto good = server_context();
  CHECK(contains(connect_error(client, server_context("expired")), "expired"));
  CHECK(contains(connect_error(client, server_context("wronghost")), "hostname mismatch"));
  CHECK(contains(connect_error(client, good, "example.com"), "hostname mismatch"));
  CHECK(contains(connect_error(client, good, "127.0.0.2"), "IP address mismatch"));
  CHECK(contains(connect_error(client, good, "::1"), "IP address mismatch"));
  CHECK(contains(connect_error(TlsContext::client(cert("wrong-ca.pem")), good), "issuer"));
  CHECK(contains(connect_error(TlsContext::client(), good), "issuer"));   // the system's CAs
  CHECK_EQ(connect_error(client, good), "(connected)");   // no old error is left behind
}

TEST_CASE("names that would weaken the check are refused") {
  const auto client = TlsContext::client(cert("ca.pem"));
  const auto good = server_context();
  CHECK_THROWS(connect(client, good, ""), TlsError);
  CHECK_THROWS(connect(client, good, ".localhost"), TlsError);
  CHECK_THROWS(connect(client, good, std::string("localhost\0.evil", 15)), TlsError);
}

TEST_CASE("TLS 1.1 is refused, 1.2 is accepted") {
  const auto client = TlsContext::client(cert("ca.pem"));
  const auto old = server_context();
  ::SSL_CTX_set_min_proto_version(old.native(), TLS1_VERSION);
  ::SSL_CTX_set_max_proto_version(old.native(), TLS1_1_VERSION);
  CHECK_THROWS(connect(client, old), TlsError);
  const auto fine = server_context();
  ::SSL_CTX_set_max_proto_version(fine.native(), TLS1_2_VERSION);
  Pair pair = connect(client, fine);
  pair.client->write_all(nk::as_bytes("x"));
  CHECK_EQ(read(*pair.server), "x");
}

TEST_CASE("mutual TLS: the server knows the client by name") {
  auto client = TlsContext::client(cert("ca.pem"));
  client.use_certificate(cert("client.pem"), cert("client.key"));
  auto server = server_context();
  server.require_client_certificate(cert("ca.pem"));
  Pair pair = connect(client, server);
  CHECK_EQ(pair.server->peer_common_name(), "sentinel-01");
}

TEST_CASE("mutual TLS: a client without the right certificate gets nowhere") {
  auto server = server_context();
  server.require_client_certificate(cert("ca.pem"));
  // With TLS 1.3 the client finishes first and learns about the refusal when it reads.
  Pair pair = connect(TlsContext::client(cert("ca.pem")), server);
  CHECK(pair.server == nullptr);
  CHECK_THROWS(read(*pair.client), std::runtime_error);

  auto stranger = server_context();
  stranger.require_client_certificate(cert("wrong-ca.pem"));
  auto client = TlsContext::client(cert("ca.pem"));
  client.use_certificate(cert("client.pem"), cert("client.key"));
  CHECK(connect(client, stranger).server == nullptr);
}

TEST_CASE("has_pending: a record that is larger than the read buffer") {
  Pair pair = connect(TlsContext::client(cert("ca.pem")), server_context());
  CHECK(!pair.server->has_pending());
  pair.client->write_all(nk::Bytes(1000, 7));
  std::uint8_t small[300];
  std::size_t total = 0;
  do total += pair.server->read_some(small); while (pair.server->has_pending());
  CHECK_EQ(total, 1000u);
  pollfd waiter{pair.server->fd(), POLLIN, 0};
  CHECK_EQ(::poll(&waiter, 1, 0), 0);   // poll() alone would never have told us about the rest
}

TEST_CASE("megabytes arrive complete") {
  Pair pair = connect(TlsContext::client(cert("ca.pem")), server_context());
  nk::Bytes sent(3'000'000);
  for (std::size_t i = 0; i < sent.size(); ++i) sent[i] = static_cast<std::uint8_t>(i * 7 + i / 256);
  std::jthread writer([&] { pair.client->write_all(sent); });
  nk::Bytes got;
  while (got.size() < sent.size()) {
    const std::size_t n = pair.server->read_some(buffer);
    got.insert(got.end(), buffer.begin(), buffer.begin() + static_cast<std::ptrdiff_t>(n));
  }
  CHECK(got == sent);
}

TEST_CASE("a proper goodbye is 0, a cut line is an error") {
  Pair polite = connect(TlsContext::client(cert("ca.pem")), server_context());
  polite.client.reset();
  CHECK_EQ(polite.server->read_some(buffer), 0u);
  CHECK_EQ(polite.server->read_some(buffer), 0u);

  Pair cut = connect(TlsContext::client(cert("ca.pem")), server_context());
  ::shutdown(cut.client->fd(), SHUT_RDWR);
  CHECK_THROWS(cut.server->read_some(buffer), std::runtime_error);
  CHECK_THROWS(cut.server->read_some(buffer), TlsError);
}

TEST_CASE("writing to a peer that has gone throws, and does not kill the program") {
  Pair pair = connect(TlsContext::client(cert("ca.pem")), server_context());
  pair.server.reset();
  bool failed = false;
  for (int i = 0; i < 50 && !failed; ++i) {
    try {
      pair.client->write_all(nk::Bytes(100'000));
    } catch (const std::runtime_error&) {
      failed = true;
    }
  }
  CHECK(failed);
}

TEST_CASE("a read timeout is EAGAIN, and the stream still works afterwards") {
  Pair pair = connect(TlsContext::client(cert("ca.pem")), server_context());
  nk::set_io_timeout(pair.server->fd(), 50ms);
  try {
    pair.server->read_some(buffer);
    CHECK(false);
  } catch (const std::system_error& e) {
    CHECK(e.code() == std::errc::resource_unavailable_try_again);
  }
  pair.client->write_all(nk::as_bytes("still here"));
  CHECK_EQ(read(*pair.server), "still here");
}

TEST_CASE("a write that gets stuck times out, and the destructor does not hang") {
  Pair pair = connect(TlsContext::client(cert("ca.pem")), server_context());
  nk::set_io_timeout(pair.client->fd(), 100ms);
  CHECK_THROWS(pair.client->write_all(nk::Bytes(50'000'000)), std::system_error);
  CHECK_THROWS(pair.client->write_all(nk::as_bytes("x")), TlsError);   // half a record is out
}

TEST_CASE("a peer that does not speak TLS, or says nothing, is an error") {
  const auto client = TlsContext::client(cert("ca.pem"));
  Sockets plain;
  nk::send_all(plain.server.get(), nk::as_bytes("HTTP/1.1 400 Bad Request\r\n\r\n"));
  CHECK_THROWS(TlsStream::connect(client, std::move(plain.client), "localhost"), TlsError);
  Sockets silent;
  nk::set_io_timeout(silent.client.get(), 50ms);
  CHECK_THROWS(TlsStream::connect(client, std::move(silent.client), "localhost"), std::system_error);
  Sockets closed;
  closed.server.reset();
  CHECK_THROWS(TlsStream::connect(client, std::move(closed.client), "localhost"), std::runtime_error);
}

TEST_CASE("files that are missing or do not match are reported") {
  CHECK_THROWS(TlsContext::client("/no/such/ca.pem"), TlsError);
  CHECK_THROWS(TlsContext::server(cert("server.pem"), cert("client.key")), TlsError);
  CHECK_THROWS(TlsContext::server("/no/such.pem", cert("server.key")), TlsError);
}

TEST_MAIN()
