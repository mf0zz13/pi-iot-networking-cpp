// The smallest honest TLS client: it knows whom it trusts and whom it wants to talk to.
//   first_tls HOST PORT [CA_FILE]        without CA_FILE: the authorities the system trusts
#include <openssl/err.h>
#include <openssl/ssl.h>

#include <chrono>
#include <csignal>
#include <cstdint>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

#include "nk/connect.hpp"
#include "nk/tcp.hpp"

using namespace std::chrono_literals;

struct Free {
  void operator()(SSL_CTX* context) const { ::SSL_CTX_free(context); }
  void operator()(SSL* session) const { ::SSL_free(session); }
};

// Reports `what`, and everything that waits in OpenSSL's error queue.
[[noreturn]] void fail(std::string what) {
  while (const unsigned long code = ::ERR_get_error()) {
    what += std::string("\n  ") + ::ERR_reason_error_string(code);
  }
  throw std::runtime_error(what);
}

int main(int argc, char** argv) {
  if (argc != 3 && argc != 4) {
    std::cerr << "usage: first_tls HOST PORT [CA_FILE]\n";
    return 2;
  }
  std::signal(SIGPIPE, SIG_IGN);   // OpenSSL calls write(), which knows no MSG_NOSIGNAL
  try {
    const std::string host = argv[1];

    // 1. The context: rules that all our connections share.
    const std::unique_ptr<SSL_CTX, Free> context(::SSL_CTX_new(::TLS_client_method()));
    if (!context) fail("SSL_CTX_new");
    if (::SSL_CTX_set_min_proto_version(context.get(), TLS1_2_VERSION) != 1) fail("TLS version");
    const int trusted = argc == 4
                            ? ::SSL_CTX_load_verify_locations(context.get(), argv[3], nullptr)
                            : ::SSL_CTX_set_default_verify_paths(context.get());
    if (trusted != 1) fail("cannot load the authorities");
    ::SSL_CTX_set_verify(context.get(), SSL_VERIFY_PEER, nullptr);   // not the default!

    // 2. An ordinary TCP connection.
    const nk::UniqueFd fd =
        nk::tcp_connect_timeout(host, static_cast<std::uint16_t>(std::stoi(argv[2])), 5s);
    nk::set_io_timeout(fd.get(), 5s);

    // 3. The session: this one connection, and the name that its certificate must carry.
    const std::unique_ptr<SSL, Free> ssl(::SSL_new(context.get()));
    if (!ssl || ::SSL_set_fd(ssl.get(), fd.get()) != 1) fail("SSL_new");
    if (::SSL_set1_host(ssl.get(), host.c_str()) != 1) fail("SSL_set1_host");
    if (::SSL_set_tlsext_host_name(ssl.get(), host.c_str()) != 1) fail("SNI");

    // 4. The handshake.
    const auto start = std::chrono::steady_clock::now();
    ::ERR_clear_error();
    if (::SSL_connect(ssl.get()) != 1) {
      const long verdict = ::SSL_get_verify_result(ssl.get());
      if (verdict == X509_V_OK) fail("handshake failed");
      fail(std::string("certificate refused: ") + ::X509_verify_cert_error_string(verdict));
    }
    const std::chrono::duration<double, std::milli> took = std::chrono::steady_clock::now() - start;
    std::cout << ::SSL_get_version(ssl.get()) << ", " << ::SSL_get_cipher_name(ssl.get())
              << ", handshake " << took.count() << " ms\n";

    // 5. From here on it is a byte stream again, like the one of module 07.
    const std::string request =
        "GET / HTTP/1.1\r\nHost: " + host + "\r\nConnection: close\r\n\r\n";
    std::size_t count = 0;
    if (::SSL_write_ex(ssl.get(), request.data(), request.size(), &count) != 1) fail("write");
    char buffer[256];
    if (::SSL_read_ex(ssl.get(), buffer, sizeof buffer, &count) != 1) fail("read");
    const std::string answer(buffer, count);
    std::cout << answer.substr(0, answer.find("\r\n")) << "\n";

    ::SSL_shutdown(ssl.get());   // say goodbye
  } catch (const std::exception& problem) {
    std::cerr << "first_tls: " << problem.what() << "\n";
    return 1;
  }
}
