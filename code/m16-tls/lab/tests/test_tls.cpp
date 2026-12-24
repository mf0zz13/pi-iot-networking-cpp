// Tests for lab/…/include/nk/tls.hpp (TODO 2 to 8). Client and server are both in this program.
#include "nk/tls.hpp"

#include <poll.h>

#include <array>
#include <cstdlib>
#include <ctime>
#include <future>
#include <optional>
#include <system_error>

#include "certs.hpp"
using namespace std::chrono_literals;
using nk::TlsContext;
using nk::TlsError;
using nk::TlsStream;
using testcerts::cert;
using testcerts::check;
using testcerts::Sockets;
using StreamPtr = std::unique_ptr<TlsStream>;

namespace {

// Debian's own configuration file already refuses old versions. Without it we see what YOUR code
// does. This runs before main(), and before OpenSSL looks at the variable.
const int no_config = ::setenv("OPENSSL_CONF", "/dev/null", 1);

TlsContext server_with(const std::string& name) {
  return TlsContext::server(cert(name + ".pem"), cert(name + ".key"));
}

struct Pair {
  StreamPtr client, server;     // null if that side refused
  std::string client_error;     // and why
  std::string server_error;
};

// Both sides must do their half of the handshake at the same time, so the server gets a thread.
// Only TlsError and system_error count as "refused". An unfinished TODO goes through to the test.
Pair meet(const TlsContext& client, const TlsContext& server, const std::string& host = "localhost") {
  Sockets sockets;
  Pair pair;
  auto accepted = std::async(std::launch::async, [&]() -> StreamPtr {
    try {
      return TlsStream::accept(server, std::move(sockets.server));
    } catch (const std::runtime_error& problem) {
      pair.server_error = problem.what();
      return nullptr;
    }
  });
  try {
    pair.client = TlsStream::connect(client, std::move(sockets.client), host);
  } catch (const std::runtime_error& problem) {
    pair.client_error = problem.what();
  }
  pair.server = accepted.get();
  return pair;
}

Pair good_pair() {
  Pair pair = meet(TlsContext::client(cert("ca.pem")), server_with("server"));
  check(pair.client != nullptr, "a good certificate was refused: " + pair.client_error);
  check(pair.server != nullptr, "the server failed: " + pair.server_error);
  return pair;
}

void expect_refusal(const Pair& pair, const std::string& reason, const std::string& story) {
  check(pair.client == nullptr, story + ", and your client connected anyway");
  check(pair.client_error.find(reason) != std::string::npos,
        story + ". Refused, but the message should contain \"" + reason + "\". It was: " +
            pair.client_error);
}

std::array<std::uint8_t, 64 * 1024> buffer;
std::string read(TlsStream& stream) {
  const std::size_t count = stream.read_some(buffer);
  return nk::to_text(nk::ByteView(buffer).first(count));
}

// Sets an environment variable for one scope.
class Setting {
 public:
  Setting(const char* name, const std::string& value) : name_(name) {
    if (const char* old = std::getenv(name)) old_ = old;
    ::setenv(name, value.c_str(), 1);
  }
  ~Setting() {
    if (old_) ::setenv(name_, old_->c_str(), 1);
    else ::unsetenv(name_);
  }
  Setting(const Setting&) = delete;
  Setting& operator=(const Setting&) = delete;

 private:
  const char* name_;
  std::optional<std::string> old_;
};

// Notes the name that the client sent as SNI.
struct SniNote {
  std::optional<std::string> name;
  void listen_to(const TlsContext& server) {
    ::SSL_CTX_set_tlsext_servername_callback(server.native(), &SniNote::note);
    ::SSL_CTX_set_tlsext_servername_arg(server.native(), this);
  }
  static int note(SSL* ssl, int*, void* self) {
    if (const char* name = ::SSL_get_servername(ssl, TLSEXT_NAMETYPE_host_name)) {
      static_cast<SniNote*>(self)->name = name;
    }
    return SSL_TLSEXT_ERR_OK;
  }
};

}  // namespace

TEST_CASE("TODO 2: TLS 1.2 is the oldest version that a context accepts") {
  const TlsContext server = server_with("server");
  check(::SSL_CTX_get_min_proto_version(server.native()) == TLS1_2_VERSION,
        "the minimum version of the context is not TLS1_2_VERSION");
}

TEST_CASE("TODO 3: a CA file that does not exist is a TlsError") {
  CHECK_THROWS(TlsContext::client("/no/such/ca.pem"), TlsError);
}

TEST_CASE("TODO 5: a good certificate, and data in both directions") {
  Pair pair = good_pair();
  pair.client->write_all(nk::as_bytes("hello"));
  CHECK_EQ(read(*pair.server), "hello");
  pair.server->write_all(nk::as_bytes("welcome"));
  CHECK_EQ(read(*pair.client), "welcome");
  CHECK_EQ(pair.client->peer_common_name(), "localhost");
}

TEST_CASE("TODO 5: an IP address that stands in the certificate is fine") {
  const Pair pair = meet(TlsContext::client(cert("ca.pem")), server_with("server"), "127.0.0.1");
  check(pair.client != nullptr, "127.0.0.1 stands in the certificate, but: " + pair.client_error);
}

TEST_CASE("TODO 5: SNI carries a name, and never an IP address") {
  const auto client = TlsContext::client(cert("ca.pem"));
  const auto server = server_with("server");
  SniNote by_name;
  by_name.listen_to(server);
  meet(client, server, "localhost");
  check(by_name.name == "localhost", "the server should see the SNI name \"localhost\", but saw " +
                                         by_name.name.value_or("none"));
  SniNote by_address;
  by_address.listen_to(server);
  meet(client, server, "127.0.0.1");
  check(!by_address.name, "the client sent an IP address as SNI name");
}

TEST_CASE("TODO 3: a certificate from an authority we do not trust is refused") {
  expect_refusal(meet(TlsContext::client(cert("wrong-ca.pem")), server_with("server")), "issuer",
                 "the certificate was signed by an authority that is not in the CA file");
}

TEST_CASE("TODO 3: no CA file means the authorities of the system, a CA file means only that one") {
  const Setting system_authorities("SSL_CERT_FILE", cert("ca.pem"));   // we play the system
  const Pair pair = meet(TlsContext::client(), server_with("server"));
  check(pair.client != nullptr,
        "the system trusts this authority, but client() without a file does not: " + pair.client_error);
  expect_refusal(meet(TlsContext::client(cert("wrong-ca.pem")), server_with("server")), "issuer",
                 "a CA file was given, and only the system trusts the server's authority");
}

TEST_CASE("TODO 5: a certificate that was issued to somebody else is refused") {
  const auto client = TlsContext::client(cert("ca.pem"));
  const std::string story = "right authority, but the certificate belongs to another name";
  expect_refusal(meet(client, server_with("wronghost")), "hostname mismatch", story);
  expect_refusal(meet(client, server_with("server"), "example.com"), "hostname mismatch", story);
  expect_refusal(meet(client, server_with("server"), "127.0.0.2"), "IP address mismatch",
                 "right authority, but the certificate belongs to another IP address");
}

TEST_CASE("TODO 6: an expired certificate is refused, and the message says so") {
  expect_refusal(meet(TlsContext::client(cert("ca.pem")), server_with("expired")), "expired",
                 "the certificate ended in 2020");
}

TEST_CASE("TODO 6: a Pi whose clock is wrong refuses good certificates, and says why") {
  const auto client = TlsContext::client(cert("ca.pem"));
  const std::time_t new_year_2025 = 1'735'689'600;
  ::X509_VERIFY_PARAM_set_time(::SSL_CTX_get0_param(client.native()), new_year_2025);
  expect_refusal(meet(client, server_with("server")), "not yet valid",
                 "the client believes it is 2025, and the certificate starts later");
}

TEST_CASE("TODO 4: names that would weaken the check are refused, before anything is sent") {
  const auto client = TlsContext::client(cert("ca.pem"));
  const auto refuse = [&client](const std::string& host, const std::string& story) {
    Sockets sockets;
    ::shutdown(sockets.server.get(), SHUT_WR);   // nobody would answer a handshake
    Pair pair;
    try {
      pair.client = TlsStream::connect(client, std::move(sockets.client), host);
    } catch (const std::runtime_error& problem) {
      pair.client_error = problem.what();
    }
    expect_refusal(pair, "bad host name", story);
  };
  refuse("", "the host name was empty");
  refuse(".localhost", "the host name began with a dot");
  refuse(std::string("localhost\0.evil", 15), "the host name contained a hidden zero byte");
}

TEST_CASE("TODO 6: a goodbye is 0, again and again") {
  Pair pair = good_pair();
  pair.client.reset();
  CHECK_EQ(pair.server->read_some(buffer), 0u);
  CHECK_EQ(pair.server->read_some(buffer), 0u);
}

TEST_CASE("TODO 6: a line that is cut without a goodbye is an error, not the end") {
  Pair pair = good_pair();
  ::shutdown(pair.client->fd(), SHUT_RDWR);   // what a meddler does
  bool thrown = false;
  try {
    pair.server->read_some(buffer);
  } catch (const std::runtime_error&) {
    thrown = true;
  }
  check(thrown, "the line was cut and read_some() reported a normal end (0)");
}

TEST_CASE("TODO 6: after a damaged record the stream refuses to go on") {
  Pair pair = good_pair();
  nk::send_all(pair.client->fd(), nk::as_bytes("this is not a TLS record"));
  CHECK_THROWS(pair.server->read_some(buffer), TlsError);
  try {
    pair.server->read_some(buffer);
  } catch (const TlsError& problem) {
    check(std::string(problem.what()).find("the connection is broken") != std::string::npos,
          "the second read tried OpenSSL again. Did you set usable_ to false?");
    return;
  }
  check(false, "the second read did not throw");
}

TEST_CASE("TODO 6: if the certificate was not the problem, the message does not blame it") {
  Sockets sockets;
  nk::send_all(sockets.server.get(), nk::as_bytes("HTTP/1.1 400 Bad Request\r\n\r\n"));
  try {
    TlsStream::connect(TlsContext::client(cert("ca.pem")), std::move(sockets.client), "localhost");
  } catch (const TlsError& problem) {
    const std::string text = problem.what();
    check(text.find("TLS connect to localhost") != std::string::npos, "the message lacks `what`: " + text);
    check(text.find(": ok") == std::string::npos, "the verdict \"ok\" helps nobody: " + text);
    return;
  }
  check(false, "the peer does not speak TLS, and connect() succeeded");
}

TEST_CASE("TODO 7: has_pending sees what poll() cannot see") {
  Pair pair = good_pair();
  CHECK(!pair.server->has_pending());
  pair.client->write_all(nk::Bytes(1000, 7));
  std::array<std::uint8_t, 300> small;
  CHECK_EQ(pair.server->read_some(small), 300u);
  pollfd waiter{pair.server->fd(), POLLIN, 0};
  CHECK_EQ(::poll(&waiter, 1, 0), 0);
  check(pair.server->has_pending(), "700 decrypted bytes are waiting, but has_pending() is false");
  std::size_t total = 300;
  while (pair.server->has_pending()) total += pair.server->read_some(small);
  CHECK_EQ(total, 1000u);
}

TEST_CASE("TODO 8: the server knows a client by the name in its certificate") {
  auto client = TlsContext::client(cert("ca.pem"));
  client.use_certificate(cert("client.pem"), cert("client.key"));
  auto server = server_with("server");
  server.require_client_certificate(cert("ca.pem"));
  const Pair pair = meet(client, server);
  check(pair.server != nullptr, "a client with a good certificate was refused: " + pair.server_error);
  CHECK_EQ(pair.server->peer_common_name(), "sentinel-01");
}

TEST_CASE("TODO 8: a client without a certificate gets nowhere") {
  auto server = server_with("server");
  server.require_client_certificate(cert("ca.pem"));
  const Pair pair = meet(TlsContext::client(cert("ca.pem")), server);
  check(pair.server == nullptr,
        "the client showed no certificate and was let in. SSL_VERIFY_PEER alone only asks for one");
  // With TLS 1.3 the client may believe that all is well until it reads for the first time.
  if (pair.client) CHECK_THROWS(pair.client->read_some(buffer), std::runtime_error);
}

TEST_CASE("TODO 8: a client certificate from another authority is refused") {
  auto client = TlsContext::client(cert("ca.pem"));
  client.use_certificate(cert("client.pem"), cert("client.key"));
  auto server = server_with("server");
  server.require_client_certificate(cert("wrong-ca.pem"));
  check(meet(client, server).server == nullptr,
        "the server trusts another authority than the one that signed the client, and let it in");
}

TEST_MAIN()
