# The handshake, in C++

**Where we are.** In lesson 2 you became a certificate authority and signed a certificate for the Pi. A signature on disk protects nobody yet. In this lesson a client and a server use it live. You write your first TLS client, on top of the TCP connection from module 14.

## Two strangers agree on a secret

TLS starts after TCP has connected. The two sides first hold a short conversation called the **handshake**. At its end they share a secret key, and the client knows whom it shares it with. This is version 1.3, the current one:

```text
 client                                  server
   | ClientHello                            |
   |   "I speak TLS 1.3 and 1.2,            |
   |    my public half is ...,              |
   |    I want sentinel.local" -----------> |
   |                                        |
   |                       ServerHello      |
   |              "1.3, my public half is"  |
   | <------------------------------------- |
   |                                        |
   |  === from here on encrypted ===        |
   |                                        |
   |                       Certificate      |
   |                       signature        |
   |                       Finished         |
   | <------------------------------------- |
   |                                        |
   | [is this certificate good?]            |
   | Finished ----------------------------> |
   |                                        |
   | <======= your bytes, both ways ======> |
```

Follow the four steps:

1. **The halves.** Each side sends the public half of a fresh key pair and calculates the shared key. These pairs are thrown away afterwards. If somebody records today's traffic and steals the server's certificate key next year, the recording stays unreadable.
2. **The certificate.** The server shows its certificate.
3. **The signature.** The server signs the conversation so far with the private key that belongs to the certificate. A thief with a copied certificate fails here. So does the meddler: he had to exchange the public halves, so the conversation that he signed for is not the one that the client heard.
4. **The decision.** The client checks the certificate. Only you can tell it what "good" means.

One detail of the first message: the name `sentinel.local` is in it. One machine may serve a hundred sites and has a certificate for each, so it must know which one to show. This field is called **SNI**, Server Name Indication. It travels *before* the encryption starts. A listener cannot read which page you fetch, but usually can see from which site.

> **Key term — cipher suite:** the set of algorithms that both sides agreed on, for example `TLS_AES_256_GCM_SHA384`: AES with 256-bit keys, sealed with GCM, and SHA-384 as hash.

## Two OpenSSL objects

| Type | Lives as long as | Holds |
|---|---|---|
| `SSL_CTX`, the context | the program | the rules: trusted authorities, oldest version, own certificate |
| `SSL`, the session | one connection | the socket, the keys, the name we expect |

Many sessions share one context. Loading the public authorities takes far longer than a handshake, so do it once.

## See it in C++

`demos/first_tls.cpp` is a complete client. Every line in it is there for a reason:

```cpp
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
```

Five calls carry the security. Only the second one makes itself felt when it is missing. Without any of the others, the program still connects to a good server, and that is the dangerous part:

| Call | Without it |
|---|---|
| `SSL_CTX_set_min_proto_version` | an attacker may push both sides down to an old, weak version, if the system's settings allow one |
| `…load_verify_locations` or `…default_verify_paths` | no authority is trusted, and every server is refused |
| `SSL_CTX_set_verify(…, SSL_VERIFY_PEER, …)` | **every certificate is accepted.** An OpenSSL client does not check unless you say so |
| `SSL_set1_host` | any valid certificate is accepted, whoever it was issued to |
| `SSL_set_tlsext_host_name` (SNI) | a server with many sites may show the wrong certificate |

The third and the fourth are different questions. "Is this passport genuine?" and "Is this the person I came to meet?" A thief can own a domain and get a perfectly genuine certificate for it. Only the name check tells him apart from your server.

## Names that need care

`SSL_set1_host` takes the host name as text, and some texts have a meaning that you would not guess:

| You pass | OpenSSL checks |
|---|---|
| `sentinel.local` | the `DNS:` entries of the SAN |
| `192.168.1.20` | the `IP:` entries, and only those |
| an empty name | **nothing. Every name is accepted** |
| `.example.com` | any name that ends in `.example.com` |

The call returns 1 in all four cases. The third row is the worst one. A device whose configuration has lost its host name would trust every certificate from the right authority. So refuse such names yourself, before you call OpenSSL.

In the lab you meet two more calls:

- `X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(ssl), "192.168.1.20")` says directly "I expect this address". `SSL_get0_param` returns the session's list of things to check. An address must not be sent as SNI. The standard allows only names there.
- `SSL_set_hostflags(ssl, X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS)` makes the name check stricter. A `*` in a certificate must then stand for a whole part, as in `*.example.com`. Odd forms such as `sen*.example.com` no longer count. Like `SSL_CTX_set_verify`, it returns `void`, so there is nothing to compare with 1.

## The rest of the program


- **`fail` empties the error queue.** OpenSSL does not use `errno` for its own errors. It puts them into a queue, sometimes several for one failure. If an old one stays behind, the next call may be blamed for it. That is why `ERR_clear_error()` stands before `SSL_connect`.
- **`SSL_get_verify_result`** gives the verdict on the certificate. The queue would only say `certificate verify failed`, and you want to know why.
- **`SIGPIPE` is ignored for the whole program.** `send_all` passes `MSG_NOSIGNAL`, as you did in module 07. OpenSSL calls `write` itself, and `write` has no such flag.
- **The order of the objects matters.** `fd` is declared before `ssl`, so the session is destroyed first and the socket is still open when it goes.

## Run it

Use one window for a server that comes with OpenSSL. It answers every request with a small page about the connection:

```text
$ ./tools/make_test_certs.sh /tmp/certs
$ cd /tmp/certs
$ openssl s_server -accept 4433 -www \
    -cert server.pem -key server.key
```

In a second window, be the client:

```text
pi@sentinel:~/course/code $ ./build/m16/first_tls localhost 4433 /tmp/certs/ca.pem
TLSv1.3, TLS_AES_256_GCM_SHA384, handshake 3.42978 ms
HTTP/1.0 200 ok
```

This run was on a PC. The handshake takes longer on the Pi, and across the internet the network's delay is added. That is a reason to keep one connection open instead of making a new one for each reading.

Now leave out the CA file, so that the client asks the system's authorities:

```text
$ ./build/m16/first_tls localhost 4433
first_tls: certificate refused: unable to get local issuer certificate
  certificate verify failed
```

The exit code is 1, and not one byte of your request was sent. That is a success: no public authority knows your practice CA.

Now a server on the internet. Here the system's authorities are the right ones. Expected on the Pi (your version, cipher and time may differ):

```text
$ ./build/m16/first_tls example.com 443
TLSv1.3, TLS_AES_256_GCM_SHA384, handshake 41.7 ms
HTTP/1.1 200 OK
```

> **Common mistake:** When a check fails, forums tell you which option turns the checking off. The error goes away and the meddler from lesson 1 comes in. An error in the check is a message about the certificate, the name, the authority or the clock. Repair that one. Lesson 4 shows how to tell them apart.

> **On the bench:** Watch the handshake from outside. In a third window start `sudo tcpdump -i lo -A port 4433`, then run `first_tls` again. The word `localhost` is readable in the first packet: SNI. Look for `GET /`. You will not find it.

## Check yourself

1. The program forgets `SSL_set1_host`. A thief owns `thief.example` and has a genuine certificate for it. He redirects your connection to his server. What happens?

<details><summary>Answer</summary>The client connects. The signature is right, the dates are right, the authority is trusted. Nobody asked whether the name is the one you wanted.</details>

2. Why does the server sign the conversation, when it has already sent its certificate?

<details><summary>Answer</summary>The certificate is public and can be copied. Only the signature proves that the sender has the private key. And because it covers this conversation, an old one cannot be used again.</details>

3. `SSL_connect` returned something other than 1, and `SSL_get_verify_result` says `X509_V_OK`. Was the certificate refused?

<details><summary>Answer</summary>No. Something else went wrong: the other side does not speak TLS, has no version in common with us, or hung up. The error queue has the details.</details>

## Recap

- The handshake makes a shared secret, and the server's signature ties that secret to its certificate.
- The context holds rules for all connections; the session holds one connection and the name you expect.
- An OpenSSL client checks nothing until you demand it: authority, `SSL_VERIFY_PEER` and name.

You have seen one refusal. There are four common ones, and one of them is the fault of your Pi.
