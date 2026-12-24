// Asks OpenSSL's judge about one certificate after another, without any network. During a
// handshake the same judge is asked the same questions.
//   judge CERT_DIR            made with tools/make_test_certs.sh
#include <openssl/err.h>
#include <openssl/pem.h>
#include <openssl/x509.h>
#include <openssl/x509_vfy.h>

#include <cstdio>
#include <ctime>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

struct Free {
  void operator()(std::FILE* file) const { std::fclose(file); }
  void operator()(X509* certificate) const { ::X509_free(certificate); }
  void operator()(X509_STORE* store) const { ::X509_STORE_free(store); }
  void operator()(X509_STORE_CTX* context) const { ::X509_STORE_CTX_free(context); }
};
template <class T>
using Owned = std::unique_ptr<T, Free>;

Owned<X509> load(const std::string& path) {
  const Owned<std::FILE> file(std::fopen(path.c_str(), "r"));
  if (!file) throw std::runtime_error("cannot open " + path);
  Owned<X509> certificate(::PEM_read_X509(file.get(), nullptr, nullptr, nullptr));
  if (!certificate) throw std::runtime_error("no certificate in " + path);
  return certificate;
}

// Would we talk to the owner of `certificate`, if we trust `authority`, want `host`, and
// believe that it is `now`?
std::string verdict(X509* certificate, X509* authority, const std::string& host, std::time_t now) {
  const Owned<X509_STORE> store(::X509_STORE_new());
  const Owned<X509_STORE_CTX> context(::X509_STORE_CTX_new());
  if (!store || !context || ::X509_STORE_add_cert(store.get(), authority) != 1 ||
      ::X509_STORE_CTX_init(context.get(), store.get(), certificate, nullptr) != 1 ||
      ::X509_STORE_CTX_set_default(context.get(), "ssl_server") != 1) {
    throw std::runtime_error("cannot prepare the check");
  }
  X509_VERIFY_PARAM* const wanted = ::X509_STORE_CTX_get0_param(context.get());
  if (::X509_VERIFY_PARAM_set1_host(wanted, host.c_str(), 0) != 1) {
    throw std::runtime_error("cannot set the name");
  }
  ::X509_VERIFY_PARAM_set_time(wanted, now);

  if (::X509_verify_cert(context.get()) == 1) return "welcome";
  ::ERR_clear_error();
  return ::X509_verify_cert_error_string(::X509_STORE_CTX_get_error(context.get()));
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: judge CERT_DIR\n";
    return 2;
  }
  try {
    const std::string dir = std::string(argv[1]) + "/";
    const Owned<X509> ours = load(dir + "ca.pem");
    const Owned<X509> other = load(dir + "wrong-ca.pem");
    const Owned<X509> good = load(dir + "server.pem");
    const Owned<X509> old = load(dir + "expired.pem");
    const Owned<X509> foreign = load(dir + "wronghost.pem");
    const std::time_t now = std::time(nullptr);
    const std::time_t year = 365 * 24 * 60 * 60;
    const std::time_t new_year_2025 = 1'735'689'600;   // seconds since 1 January 1970

    std::cout << "good certificate:       " << verdict(good.get(), ours.get(), "localhost", now)
              << "\nanother CA trusted:     " << verdict(good.get(), other.get(), "localhost", now)
              << "\nissued to someone else: " << verdict(foreign.get(), ours.get(), "localhost", now)
              << "\nended in 2020:          " << verdict(old.get(), ours.get(), "localhost", now)
              << "\n\nThe good one again, but our clock is wrong:"
              << "\nit says 1 January 1970: " << verdict(good.get(), ours.get(), "localhost", 0)
              << "\nit says 1 January 2025: " << verdict(good.get(), ours.get(), "localhost", new_year_2025)
              << "\nit is 20 years ahead:   " << verdict(good.get(), ours.get(), "localhost", now + 20 * year)
              << "\n";
  } catch (const std::exception& problem) {
    std::cerr << "judge: " << problem.what() << "\n";
    return 1;
  }
}
