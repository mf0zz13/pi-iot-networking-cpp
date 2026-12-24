# Tutorial: padlock, a light for "really you"

Browsers show a small padlock when a server has proved who it is. You are going to build one for your breadboard. `padlock` fetches a page over HTTPS. Green means: verified and answered. Red means: the certificate was refused. The button asks again.

You need the breadboard, two SSH windows and about 45 minutes. The user `pi` may use the LEDs and the button through the groups you know, so only the clock experiment in step 6 needs `sudo`. (No breadboard at hand? Put `NK_SIM=1` in front of `./padlock`. The LED lines below were recorded that way.)

## Step 1: A server that you control

**Goal:** a server for practice, with certificates you can break at will.

In window 1:

```text
pi@sentinel:~/course/code $ ./tools/make_test_certs.sh /tmp/certs
pi@sentinel:~/course/code $ cd /tmp/certs
pi@sentinel:/tmp/certs $ openssl s_server -accept 4433 -www \
    -cert server.pem -key server.key
```

In window 2, let a program that you trust go first:

```text
$ curl -sS --cacert /tmp/certs/ca.pem https://localhost:4433/ | head -3
$ curl -sS https://localhost:4433/
```

**What you should see.** The first command prints the beginning of a small page. The second one prints an error that contains `unable to get local issuer certificate`.

**Why.** Before you test your own client, you know what the right answers are: yes with our CA, no without it. If your program later says something else, the fault is in your program.

## Step 2: Shake hands

**Goal:** a verified handshake, and no more.

Create `~/bench/padlock.cpp`. Nearly all includes for the whole tutorial come now:

```cpp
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
  if (::SSL_connect(session.get()) == 1) return session;
  const long verdict = ::SSL_get_verify_result(session.get());
  if (verdict == X509_V_OK) fail("handshake");
  ::ERR_clear_error();
  throw Refused(::X509_verify_cert_error_string(verdict));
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
    const Context context = make_context(ca_file);
    const nk::UniqueFd fd = nk::tcp_connect_timeout(host, port, 5s);
    nk::set_io_timeout(fd.get(), 5s);
    const Session session = shake_hands(context, fd.get(), host);
    std::cout << host << ": " << ::SSL_get_version(session.get()) << ", "
              << ::SSL_get_cipher_name(session.get()) << std::endl;
  } catch (const Refused& problem) {
    std::cout << "REFUSED " << argv[1] << ": " << problem.what() << std::endl;
    return 1;
  } catch (const std::exception& problem) {
    std::cerr << "padlock: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it.** OpenSSL is a library of its own, so the linker has to be told: `-lssl -lcrypto`, at the end of the line.

```text
pi@sentinel:~/bench $ g++ -std=c++20 -Wall -Wextra -Wpedantic -g \
    -I ~/course/code/netkit/include padlock.cpp \
    -o padlock -lssl -lcrypto
pi@sentinel:~/bench $ ./padlock localhost 4433 /tmp/certs/ca.pem
localhost: TLSv1.3, TLS_AES_256_GCM_SHA384
pi@sentinel:~/bench $ ./padlock localhost 4433
REFUSED localhost: unable to get local issuer certificate
```

The compiler gives one warning: `unused parameter 'host'` in `shake_hands`. Remember it.

**Why.** `Refused` is a type of its own, because it will get its own LED. A refused certificate and a missing network are different news. Everything else stays an ordinary exception.

It looks finished. Now stop the server in window 1 with Ctrl-C, and start it with a certificate that belongs to somebody else:

```text
$ openssl s_server -accept 4433 -www \
    -cert wronghost.pem -key wronghost.key
```

```text
$ ./padlock localhost 4433 /tmp/certs/ca.pem
localhost: TLSv1.3, TLS_AES_256_GCM_SHA384
```

It connects. The certificate says `wrong.example`, and we wanted `localhost`. Every signature is genuine, and we are talking to the wrong server. The compiler had seen it coming: `shake_hands` is told which host we want and never uses it.

## Step 3: Say whom you expect

**Goal:** close that hole.

In `shake_hands`, add two lines between the `SSL_set_fd` line and the `SSL_connect` line:

```cpp
  if (::SSL_set1_host(session.get(), host.c_str()) != 1) fail("name");
  if (::SSL_set_tlsext_host_name(session.get(), host.c_str()) != 1) fail("SNI");
```

**Run it** against the same wrong server:

```text
$ ./padlock localhost 4433 /tmp/certs/ca.pem
REFUSED localhost: hostname mismatch
```

**Why.** The first line makes the name part of the check. The second one sends it to the server as SNI, so that a server with many sites can choose the right certificate. The second line protects nothing. If you had added only that one, the program would still have connected.

Try the third bad certificate too. Start the server with `expired.pem` and `expired.key`:

```text
$ ./padlock localhost 4433 /tmp/certs/ca.pem
REFUSED localhost: certificate has expired
```

Then go back to `server.pem` and `server.key`.

## Step 4: Ask for the page

**Goal:** speak HTTP through the new pipe.

Put this function above `main`:

```cpp
nk::HttpResponse get_page(const Session& session, const std::string& host) {
  const nk::Headers headers{{"Host", host}, {"Connection", "close"}};
  const std::string request = nk::serialize(nk::HttpRequest{"GET", "/", headers, ""});
  std::size_t count = 0;
  if (::SSL_write_ex(session.get(), request.data(), request.size(), &count) != 1) fail("write");

  nk::HttpResponseParser parser;
  std::array<std::uint8_t, 4096> buffer;
  while (true) {
    if (const auto response = parser.next()) return *response;
    ::ERR_clear_error();   // SSL_get_error also looks at the queue: begin with an empty one
    const int result = ::SSL_read_ex(session.get(), buffer.data(), buffer.size(), &count);
    if (result == 1) {
      parser.feed(nk::ByteView(buffer).first(count));
    } else if (::SSL_get_error(session.get(), result) == SSL_ERROR_ZERO_RETURN) {
      parser.finish();   // a real goodbye. This parser throws if a part is missing.
      if (const auto response = parser.next()) return *response;
      throw nk::ParseError("no answer");
    } else {
      fail("read");      // silence, or a line that was cut
    }
  }
}
```

In `main`, add two lines after the one that prints the version and the cipher:

```cpp
    const nk::HttpResponse response = get_page(session, host);
    std::cout << "status " << response.status << ", " << response.body.size() << " bytes" << std::endl;
```

**Run it:**

```text
$ ./padlock localhost 4433 /tmp/certs/ca.pem
localhost: TLSv1.3, TLS_AES_256_GCM_SHA384
status 200, 5102 bytes
```

(The number of bytes varies a little.)

**Why.** The parser is the one you built in module 15. It gets the same bytes as over plain TCP and never learns about the encryption.

Look at the two ways in which the loop can end early. This practice server sends no `Content-Length`, so the end of the connection marks the end of the page. That is only safe because TLS has a real goodbye. `SSL_ERROR_ZERO_RETURN` means that the server has said it, and `parser.finish()` may trust it. Any other end means silence or a cut line, and the page is thrown away. `SSL_get_error` needs to know what the failed call returned, so `result` keeps it.

## Step 5: Four signs on the breadboard

**Goal:** the LEDs tell the story, without a screen.

Add `#include <unistd.h>` below `#include <sys/timex.h>`. This step uses `sleep` from it.

Put these two functions above `main`:

```cpp
void show(nk::Bench& bench, bool red, bool yellow, bool green) {
  bench.red->set(red);
  bench.yellow->set(yellow);
  bench.green->set(green);
}

void check(nk::Bench& bench, const std::string& host, std::uint16_t port, const std::string& ca_file) {
  show(bench, false, true, false);
  try {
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
```

`check` now does the work of `main`. In `main`, replace everything from `const Context context` down to and including the `catch (const Refused&…)` block with this. The last `catch` stays:

```cpp
    nk::Bench bench = nk::open_bench();
    check(bench, host, port, ca_file);
    ::sleep(3);   // time to look
    show(bench, false, false, false);
```

**Run it** with the good server, then stop the server and run it again:

```text
$ NK_SIM=1 ./padlock localhost 4433 /tmp/certs/ca.pem
[yellow] ON
localhost: TLSv1.3, TLS_AES_256_GCM_SHA384
status 200, 5102 bytes
[yellow] off
[green] ON
[green] off
$ NK_SIM=1 ./padlock localhost 4433 /tmp/certs/ca.pem
[yellow] ON
could not check localhost: connect to localhost:4433: Connection refused
[red] ON
[red] off
[yellow] off
```

On the breadboard: first green, and the second time red and yellow together. With the certificate `wronghost.pem`, red is lit alone.

**Why.** Look at the order inside `check`. Green comes last, after the answer has arrived. In between there are five calls that can throw, and each of them leads to a `catch` that shows something red. There is no path on which the light stays green by accident.

## Step 6: The clock and the button

**Goal:** never judge a certificate with a wrong clock, and check again when somebody asks.

Put this function above `check`:

```cpp
bool clock_is_set() {
  timex state{};
  if (::adjtimex(&state) < 0) nk::throw_errno("adjtimex");
  return state.maxerror < 16'000'000;   // microseconds; see lesson 4
}
```

In `main`, replace the four lines from step 5 with a loop. `sleep` goes with them, so you can delete `#include <unistd.h>` again:

```cpp
    nk::SignalFd signals({SIGINT, SIGTERM});
    nk::Bench bench = nk::open_bench();
    std::array<pollfd, 2> waiting{{{bench.button->fd(), POLLIN, 0}, {signals.fd(), POLLIN, 0}}};
    bool due = true;   // a check is wanted, but may have to wait for the clock
    if (!clock_is_set()) {
      std::cout << "the clock is not set yet, waiting" << std::endl;
      show(bench, false, true, false);
    }
    while (true) {
      if (due && clock_is_set()) {
        check(bench, host, port, ca_file);
        due = false;
      }
      if (::poll(waiting.data(), waiting.size(), due ? 500 : -1) < 0) nk::throw_errno("poll");
      if (signals.read_signal()) break;
      while (const auto event = bench.button->read_event()) due = due || event->pressed;
    }
    show(bench, false, false, false);
```

**Run it** and press the button a few times. Stop or restart the server in between, and watch the LEDs follow. Ctrl-C ends the program and switches them off.

Then take the clock away. Expected on the Pi:

```text
$ sudo timedatectl set-ntp false
$ sudo date -s "2025-01-01"
$ ./padlock localhost 4433 /tmp/certs/ca.pem
the clock is not set yet, waiting
```

Yellow stays on. In the other window, enter `sudo timedatectl set-ntp true`. A few seconds later the program continues by itself and the LED turns green.

**Why.** A Pi 4B has no battery-backed clock, so this is what happens after every power-on. We could have checked at once and shown red. That would be wrong: nothing is the matter with the server. And we could have stopped the program. Then somebody would have to start it again. `due` remembers that a check is wanted, and `poll` wakes up twice a second until the clock is ready. The button and Ctrl-C work during that time, because the program waits in only one place.

> **Common mistake:** Waiting for the clock with a loop around `sleep`. It works, until you press Ctrl-C. `SignalFd` has blocked the signal (module 14), and nobody reads it while the loop sleeps.

## Step 7: Out into the world

**Goal:** the first HTTPS request from your Pi to the internet.

```text
$ ./padlock example.com
```

Expected on the Pi: a line with the version and the cipher, then `status 200` and the size of the page, and the green LED. This time there was no CA file. The system's authorities vouched for a server that you had never met.

There are public servers with broken certificates for exactly this kind of test. If `badssl.com` is still running, `./padlock expired.badssl.com` and `./padlock wrong.host.badssl.com` should turn the red LED on. The site belongs to others, so the reason it reports may differ from what the name suggests.

## What you built

A client that trusts nobody without proof, waits until it can judge, and says what is wrong with three LEDs. The finished version is in `m16-tls/tutorial/padlock.cpp`.

It has one weakness: HTTP, TLS and LEDs are tangled together in one file, and the next program would have to repeat all of it. In the lab you put the checks into a class, once, so that no later program can forget one.
