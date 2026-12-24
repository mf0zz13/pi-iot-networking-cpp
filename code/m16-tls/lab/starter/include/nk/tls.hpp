// Lab 16 — TODO 2 to 8 are in this file. Everything else is given.
// An unfinished TODO throws. It never connects without its check: a half-built lock stays shut.
// M16 — an encrypted, authenticated Stream, built on OpenSSL (3.0 or newer).
#pragma once
#include <arpa/inet.h>
#include <fcntl.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

#include <cerrno>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/stream.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

struct TlsError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

namespace detail {

// OpenSSL keeps its errors in a queue. Empty it completely: an old error that stays behind would
// be blamed on the next call, which may have worked perfectly.
[[noreturn]] inline void throw_tls_error(std::string message) {
  while (const unsigned long code = ::ERR_get_error()) {
    char text[256];
    ::ERR_error_string_n(code, text, sizeof text);
    message += std::string(": ") + text;
  }
  throw TlsError(message);
}

// OpenSSL is a C library: every object has its own free function. As deleters of unique_ptr they
// run by themselves, on every path out of a function.
struct SslFree {
  void operator()(SSL_CTX* p) const { ::SSL_CTX_free(p); }
  void operator()(SSL* p) const { ::SSL_free(p); }
  void operator()(X509* p) const { ::X509_free(p); }
};

inline bool is_ip_address(const std::string& host) {
  in6_addr ignored;   // big enough for both kinds
  return ::inet_pton(AF_INET, host.c_str(), &ignored) == 1 ||
         ::inet_pton(AF_INET6, host.c_str(), &ignored) == 1;
}

}  // namespace detail

// The settings that many connections share: whom we trust, and who we are.
class TlsContext {
 public:
  // Trusts the authorities in ca_file. Without a file: those that the system trusts.
  static TlsContext client(const std::string& ca_file = "") {
    TlsContext context(::TLS_client_method());
    SSL_CTX* ctx = context.native();
    // TODO 3: whom do we trust, and do we insist on it?
    //         - ca_file is empty: the authorities of the system. If that fails:
    //           detail::throw_tls_error("system CA files").
    //         - otherwise: only the authorities in ca_file. Use trust() at the end of this class.
    //         - Then switch the check of the server's certificate on. It is off by default!
    (void)ctx;       // delete these two lines
    (void)ca_file;
    throw std::logic_error("TODO 3: TlsContext::client");
    return context;
  }

  static TlsContext server(const std::string& cert_file, const std::string& key_file) {
    TlsContext context(::TLS_server_method());
    context.use_certificate(cert_file, key_file);
    return context;
  }

  // Shows this certificate to the peer. A client needs it only for mutual TLS.
  void use_certificate(const std::string& cert_file, const std::string& key_file) {
    if (::SSL_CTX_use_certificate_chain_file(native(), cert_file.c_str()) != 1) {
      detail::throw_tls_error("certificate " + cert_file);
    }
    // This also checks that the key belongs to the certificate.
    if (::SSL_CTX_use_PrivateKey_file(native(), key_file.c_str(), SSL_FILETYPE_PEM) != 1) {
      detail::throw_tls_error("private key " + key_file);
    }
  }

  // For servers: accept only clients that show a certificate signed by this authority.
  void require_client_certificate(const std::string& ca_file) {
    // TODO 8: trust the authority in ca_file. Then ask every client for its certificate, and
    //         refuse those that have none. That takes two flags: see the table in lesson 5.
    (void)ca_file;   // delete this line
    throw std::logic_error("TODO 8: require_client_certificate");
    // A server that checks clients must give its sessions a name. Without one, OpenSSL refuses
    // every client that tries to resume an earlier session.
    static constexpr unsigned char name[] = "netkit";
    ::SSL_CTX_set_session_id_context(native(), name, sizeof name - 1);
  }

  SSL_CTX* native() const { return ctx_.get(); }

 private:
  explicit TlsContext(const SSL_METHOD* method) {
    ::ERR_clear_error();
    ctx_.reset(::SSL_CTX_new(method));
    if (!ctx_) detail::throw_tls_error("SSL_CTX_new");
    // TODO 2: which old versions of TLS do we refuse? Set the oldest one that we accept: TLS 1.2.
    //         If the call fails: detail::throw_tls_error("minimum TLS version").
    throw std::logic_error("TODO 2: the oldest TLS version");
    // OpenSSL uses write(), so we cannot pass MSG_NOSIGNAL as send_all() does. Switch SIGPIPE
    // off for the whole program, unless the program has already made its own choice.
    struct sigaction current {};
    if (::sigaction(SIGPIPE, nullptr, &current) == 0 && current.sa_handler == SIG_DFL) {
      std::signal(SIGPIPE, SIG_IGN);
    }
  }

  void trust(const std::string& ca_file) {
    if (::SSL_CTX_load_verify_locations(native(), ca_file.c_str(), nullptr) != 1) {
      detail::throw_tls_error("CA file " + ca_file);
    }
  }

  std::unique_ptr<SSL_CTX, detail::SslFree> ctx_;
};

// One TLS connection over a connected, blocking socket. Use it from one thread at a time.
class TlsStream : public Stream {
 public:
  // Performs the handshake as a client. Throws TlsError unless the certificate is signed by an
  // authority we trust, is valid today, and was issued to `hostname` (a name or an IP address).
  static std::unique_ptr<TlsStream> connect(const TlsContext& context, UniqueFd fd,
                                            const std::string& hostname) {
    // TODO 4: some names would quietly weaken the check below. OpenSSL takes an empty name as "do
    //         not check the name" and a leading dot as "any subdomain", and a C string ends at a
    //         hidden '\0'. For these three: throw TlsError("TLS: bad host name").
    (void)hostname;   // delete this line
    throw std::logic_error("TODO 4: refuse dangerous host names");
    std::unique_ptr<TlsStream> stream(new TlsStream(context, std::move(fd)));
    SSL* ssl = stream->ssl_.get();
    // TODO 5: SSL_VERIFY_PEER alone checks signatures and dates, for whatever name. Tell OpenSSL
    //         who we expect at the other end.
    //         - An IP address (detail::is_ip_address): X509_VERIFY_PARAM_set1_ip_asc() on
    //           SSL_get0_param(ssl).
    //         - A name: SSL_set1_host(). Before it, this line refuses odd wildcards such as
    //           "sen*.example":
    //             ::SSL_set_hostflags(ssl, X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);
    //           And for names only, SNI: SSL_set_tlsext_host_name(). An address must not be sent.
    //         SSL_set_hostflags() returns nothing. The other three calls return 1 for success.
    //         Otherwise: detail::throw_tls_error("...").
    (void)ssl;   // delete this line
    throw std::logic_error("TODO 5: say who we expect");
    stream->handshake(::SSL_connect, "TLS connect to " + hostname);
    return stream;
  }

  // Performs the handshake as a server.
  static std::unique_ptr<TlsStream> accept(const TlsContext& context, UniqueFd fd) {
    std::unique_ptr<TlsStream> stream(new TlsStream(context, std::move(fd)));
    stream->handshake(::SSL_accept, "TLS accept");
    return stream;
  }

  // Says goodbye properly (close_notify), but does not insist: a peer that has stopped reading
  // must not be able to block a destructor.
  ~TlsStream() override {
    if (!usable_) return;
    ::ERR_clear_error();
    ::fcntl(fd_.get(), F_SETFL, O_NONBLOCK);
    ::SSL_shutdown(ssl_.get());
    ::ERR_clear_error();
  }

  TlsStream(const TlsStream&) = delete;
  TlsStream& operator=(const TlsStream&) = delete;

  // 0 = the peer said goodbye. If the connection ends without a goodbye, this throws: somebody
  // may have cut the line to hide the rest of the message from us.
  std::size_t read_some(std::span<std::uint8_t> buffer) override {
    if (buffer.empty()) throw std::invalid_argument("read_some: empty buffer");
    std::size_t count = 0;
    const bool open = run("TLS read", [&] {
      return ::SSL_read_ex(ssl_.get(), buffer.data(), buffer.size(), &count);
    });
    return open ? count : 0;
  }

  void write_all(ByteView data) override {
    if (data.empty()) return;
    std::size_t count = 0;
    try {
      // On a blocking socket, one call writes everything.
      run("TLS write", [&] {
        return ::SSL_write_ex(ssl_.get(), data.data(), data.size(), &count);
      });
    } catch (...) {
      // Perhaps half of a record is out. Nothing that we send after that would make sense.
      usable_ = false;
      throw;
    }
  }

  int fd() const override { return fd_.get(); }

  // TLS decrypts a whole record (up to 16 KiB) at a time. If the buffer of read_some() was
  // smaller, the rest waits inside OpenSSL, where poll() cannot see it.
  bool has_pending() const override {
    // TODO 7: SSL_pending() knows how many decrypted bytes are waiting.
    throw std::logic_error("TODO 7: has_pending");
  }

  // Who the peer is, according to its verified certificate. Empty if it did not show one.
  std::string peer_common_name() const {
    const std::unique_ptr<X509, detail::SslFree> cert(::SSL_get1_peer_certificate(ssl_.get()));
    if (!cert) return "";
    const X509_NAME* subject = ::X509_get_subject_name(cert.get());
    const int index = ::X509_NAME_get_index_by_NID(subject, NID_commonName, -1);
    if (index < 0) return "";
    const ASN1_STRING* name = ::X509_NAME_ENTRY_get_data(::X509_NAME_get_entry(subject, index));
    unsigned char* utf8 = nullptr;
    const int length = ::ASN1_STRING_to_UTF8(&utf8, name);
    if (length < 0) detail::throw_tls_error("common name");
    const std::string result(reinterpret_cast<const char*>(utf8), static_cast<std::size_t>(length));
    ::OPENSSL_free(utf8);
    return result;
  }

 private:
  TlsStream(const TlsContext& context, UniqueFd fd) : fd_(std::move(fd)) {
    ::ERR_clear_error();
    ssl_.reset(::SSL_new(context.native()));
    if (!ssl_ || ::SSL_set_fd(ssl_.get(), fd_.get()) != 1) detail::throw_tls_error("SSL_new");
  }

  void handshake(int (*step)(SSL*), const std::string& what) {
    usable_ = true;
    try {
      if (!run(what, [&] { return step(ssl_.get()); })) throw TlsError(what + ": peer closed");
    } catch (...) {
      usable_ = false;   // there is no session yet that we could say goodbye to
      throw;
    }
  }

  // Runs one OpenSSL operation (which returns 1 for success) and sorts out what went wrong.
  // Returns false if the peer has closed the connection properly.
  template <class Operation>
  bool run(const std::string& what, Operation operation) {
    if (!usable_) throw TlsError(what + ": the connection is broken");
    while (true) {
      ::ERR_clear_error();   // SSL_get_error() looks at the queue, so begin with an empty one
      errno = 0;
      const int result = operation();
      if (result == 1) return true;
      const int saved_errno = errno;
      switch (::SSL_get_error(ssl_.get(), result)) {
        case SSL_ERROR_ZERO_RETURN:
          // TODO 6: the peer has sent its goodbye (close_notify). See the comment above run().
          throw std::logic_error("TODO 6: the peer said goodbye");
        case SSL_ERROR_WANT_READ:
        case SSL_ERROR_WANT_WRITE:
          if (saved_errno != EAGAIN) continue;   // a signal interrupted it: the same call again
          errno = saved_errno;                   // the timeout of the socket ran out
          throw_errno(what);
        case SSL_ERROR_SYSCALL:
          usable_ = false;
          if (saved_errno == 0) throw TlsError(what + ": connection lost");
          errno = saved_errno;
          throw_errno(what);
        default: {
          // TODO 6: everything else is serious: a refused certificate, a changed byte, a line that
          //         was cut without a goodbye.
          //         - This connection must never be used again: say so in usable_.
          //         - SSL_get_verify_result() gives the verdict on the certificate. If it is
          //           X509_V_OK, the certificate was not the problem: throw_tls_error(what).
          //           Otherwise add the reason, because the red LED needs an explanation:
          //           what + ": " + X509_verify_cert_error_string(verdict).
          //         throw_tls_error() adds the error queue by itself, and it never returns.
          throw std::logic_error("TODO 6: " + what + " failed");
        }
      }
    }
  }

  UniqueFd fd_;                                  // declared first, so closed last
  std::unique_ptr<SSL, detail::SslFree> ssl_;
  bool usable_ = false;                          // false before the handshake and after an error
};

}  // namespace nk
