# Lab walkthrough: stream.hpp and tls.hpp

If `./check.sh 16` passes with and without `SAN=1`, your version is right. Compare the decisions, not the spelling. The reference is in `m16-tls/lab/solution/include/nk/`.

Bugs in this lab have something in common. A program with a wrong security decision does not crash. It connects, and it looks finished. That is why most tests here check that something does *not* work.

## TODO 1: TcpStream

```cpp
class TcpStream : public Stream {
 public:
  explicit TcpStream(UniqueFd fd) : fd_(std::move(fd)) {}

  std::size_t read_some(std::span<std::uint8_t> buffer) override {
    return recv_some(fd_.get(), buffer);
  }
  void write_all(ByteView data) override { send_all(fd_.get(), data); }
  int fd() const override { return fd_.get(); }

 private:
  UniqueFd fd_;
};
```

Three lines, and none of them adds anything. That is right: the interface was modelled on module 07, so that the plain stream has nothing to do. `has_pending` is not here, because the version in `Stream` returns `false`, and that is true for plain TCP. Whatever has arrived is in the socket, where `poll` can see it.

**A wrong version people write:** a loop in `read_some` that fills the whole buffer. The first test then waits for 58 more bytes that never come, and fails with a timeout.

## TODO 2: the oldest version

```cpp
    // TLS 1.0 and 1.1 have known weaknesses, and nothing that we talk to needs them.
    if (::SSL_CTX_set_min_proto_version(ctx_.get(), TLS1_2_VERSION) != 1) {
      detail::throw_tls_error("minimum TLS version");
    }
```

It stands in the constructor, and both `client()` and `server()` go through it. A check in one of them would be forgotten in the other.

**A wrong version people write:** none at all, "because my system refuses old versions anyway". Debian's configuration does so today. The test switches that configuration off and looks at *your* setting:

```text
  FAIL  TODO 2: TLS 1.2 is the oldest version that a context accepts
        the minimum version of the context is not TLS1_2_VERSION
```

A decision that matters should be visible in your own code.

## TODO 3: whom do we trust?

```cpp
  // Trusts the authorities in ca_file. Without a file: those that the system trusts.
  static TlsContext client(const std::string& ca_file = "") {
    TlsContext context(::TLS_client_method());
    SSL_CTX* ctx = context.native();
    if (ca_file.empty()) {
      if (::SSL_CTX_set_default_verify_paths(ctx) != 1) detail::throw_tls_error("system CA files");
    } else {
      context.trust(ca_file);
    }
    // OpenSSL clients do NOT check the certificate unless you say this. Encryption without
    // verification only means that you talk to the attacker in private.
    ::SSL_CTX_set_verify(ctx, SSL_VERIFY_PEER, nullptr);
    return context;
  }
```

Two decisions. The `if` chooses the authorities. The last call insists on them.

**Wrong version 1:** the call to `SSL_CTX_set_verify` is missing. Data flows, the encryption works, and five tests fail at once:

```text
        the certificate was signed by an authority that is not in the CA
        file, and your client connected anyway
```

If your program only ever meets good servers, you never notice this one.

**Wrong version 2:** load the system's authorities *and* the file, "to be on the safe side". It is the unsafe side. A device that should talk only to your own server now also believes more than a hundred public authorities:

```text
        a CA file was given, and only the system trusts the server's
        authority, and your client connected anyway
```

## TODO 4: names that weaken the check

```cpp
    // OpenSSL would take an empty name as "do not check the name", and a leading dot as "any
    // subdomain". A C string would end at a hidden NUL. None of that may happen by accident.
    if (hostname.empty() || hostname[0] == '.' || hostname.find('\0') != std::string::npos) {
      throw TlsError("TLS: bad host name");
    }
```

These names look like typing mistakes, and OpenSSL gives each of them a meaning. An empty name means "do not check the name". A device whose configuration has lost its `host =` line would then accept everybody. `.localhost` means "any name that ends like this". And a C string ends at the first zero byte: `localhost\0.evil` would be checked as `localhost`, while another part of your program may read all of it.

The order inside the `if` matters. `hostname[0]` is looked at only when the name is not empty.

When something is missing or strange, a secure program should end up closed. You saw this principle in module 08, where a mistyped address must not become `0.0.0.0`.

## TODO 5: say whom you expect

```cpp
    // SSL_VERIFY_PEER alone checks only the signatures. A certificate that a thief legally got
    // for his own domain would pass, so the name must be checked as well.
    if (detail::is_ip_address(hostname)) {
      if (::X509_VERIFY_PARAM_set1_ip_asc(::SSL_get0_param(ssl), hostname.c_str()) != 1) {
        detail::throw_tls_error("expected IP address");
      }
    } else {
      ::SSL_set_hostflags(ssl, X509_CHECK_FLAG_NO_PARTIAL_WILDCARDS);
      if (::SSL_set1_host(ssl, hostname.c_str()) != 1) detail::throw_tls_error("expected name");
      // SNI: say which site we want, because one server may hold the certificates of many. The
      // standard allows it only for names, not for IP addresses.
      if (::SSL_set_tlsext_host_name(ssl, hostname.c_str()) != 1) detail::throw_tls_error("SNI");
    }
```

An IP address and a name stand in different entries of the certificate, so there are two branches. `SSL_set_hostflags` is the one call without a check, because it returns `void`. The names of the calls are ugly, but the decision is simple: *this* session must end at *this* host.

**Wrong version 1:** only the SNI line. It contains the host name, so it looks like a check. It is a request to the server, and a meddler does not care about requests:

```text
        right authority, but the certificate belongs to another name, and
        your client connected anyway
```

**Wrong version 2:** one branch for everything. OpenSSL 3 is kind here: `SSL_set1_host` recognises an address and checks it as one. SNI does not, and the test sees it:

```text
        the client sent an IP address as SNI name
```

The standard forbids addresses in this field, and some servers refuse the connection because of it.

## TODO 6: what went wrong?

Every OpenSSL operation goes through `run`. You wrote two of its cases. The goodbye:

```cpp
        case SSL_ERROR_ZERO_RETURN:
          return false;
```

`read_some` turns this `false` into 0. `usable_` stays true, so a second call asks again and gets 0 again.

And everything that is serious:

```cpp
        default: {
          usable_ = false;
          // "certificate verify failed" does not help much. This says why: expired, wrong name,
          // unknown authority, or not valid yet (on a Pi, look at the clock first).
          const long verdict = ::SSL_get_verify_result(ssl_.get());
          if (verdict == X509_V_OK) detail::throw_tls_error(what);
          detail::throw_tls_error(what + ": " + ::X509_verify_cert_error_string(verdict));
        }
```

`usable_ = false` comes first, because both ways out of the block throw. It has two effects. Further calls are refused, and the destructor does not try to say goodbye over a broken connection.

Then the verdict. If it is `X509_V_OK`, the certificate was not the problem, and saying "ok" in an error message would only confuse.

**Wrong version 1:** `return false;` in the default branch, "the connection is over, one way or another". Eight tests fail. The most important one:

```text
  FAIL  TODO 6: a line that is cut without a goodbye is an error, not the end
        the line was cut and read_some() reported a normal end (0)
```

The meddler could now decide where your message ends.

**Wrong version 2:** no `usable_ = false`. The first error is reported, and the next call goes back to OpenSSL with a session that has lost its place:

```text
        the second read tried OpenSSL again. Did you set usable_ to false?
```

**Wrong version 3:** the message without the verdict. The connection is refused correctly, but with `certificate verify failed` for all four reasons. Think of the Pi with the wrong clock. `certificate is not yet valid` sends you to `timedatectl`. The general text sends you to the server, where everything is fine.

The two cases between yours were given. `WANT_READ` with `EAGAIN` is the timeout of module 07. After a timeout in `read_some`, the stream still works. `write_all` is stricter: its `catch` block sets `usable_` to false even then, because half a record may already be out. `SSL_ERROR_SYSCALL` is an error of the socket itself, so `errno` has the reason.

## TODO 7: has_pending

```cpp
  bool has_pending() const override { return ::SSL_pending(ssl_.get()) > 0; }
```

**A wrong version people write:** leave the `return false` of the plain stream. Everything works as long as messages are small. The test sends 1000 bytes into a buffer of 300, and 700 are left where `poll` cannot see them. In a device, this bug shows up as a command that is obeyed one command too late.

## TODO 8: guests with a passport

```cpp
  void require_client_certificate(const std::string& ca_file) {
    trust(ca_file);
    ::SSL_CTX_set_verify(native(), SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT, nullptr);
    // A server that checks clients must give its sessions a name. Without one, OpenSSL refuses
    // every client that tries to resume an earlier session.
    static constexpr unsigned char name[] = "netkit";
    ::SSL_CTX_set_session_id_context(native(), name, sizeof name - 1);
  }
```

`trust` says whom we believe. The first flag asks, the second insists. The session name below them was given: without it, OpenSSL refuses clients that resume an earlier session.

**A wrong version people write:** only `SSL_VERIFY_PEER`, as in `client()`. A client with a wrong certificate is refused, so a quick test looks good. A client with none is let in:

```text
        the client showed no certificate and was let in. SSL_VERIFY_PEER
        alone only asks for one
```

Why is one flag enough for the client? Because a TLS server always has to show a certificate. Only a client may arrive without one.

## The given server

Three lines in `led_vault.cpp` are worth a look.

- `set_io_timeout` stands *before* `TlsStream::accept`. The handshake waits for the visitor. Without a limit, one silent visitor would block the desk for ever, as in module 08.
- The refusal is caught inside the loop. A stranger must not be able to stop the server by being refused.
- `LineTalk` takes a `Stream&`. Give it a `TcpStream`, and the same lines travel unprotected. Protocol and protection don't know each other.

> **Pi 4B limit:** Neither header looks at the clock, on purpose. A library cannot know whether waiting is allowed. That is the task of the program, as in `padlock`: a Pi 4B without a battery-backed clock must wait for NTP before it judges a certificate.

## Where this goes next

- **Module 17** writes MQTT on top of `Stream`. It is tested over plain TCP and then used over TLS, without changing a line. It also needs `has_pending`: a broker likes to send several messages at once.
- **Module 21** uses signatures again, this time for software updates. The device then checks a file in the same way as it checks a server here.
- **Module 22** connects Sentinel through `TlsStream`. Each device has a certificate of its own, so you can lock out a stolen one alone: refuse its name, because the certificate itself stays genuine until it expires.
