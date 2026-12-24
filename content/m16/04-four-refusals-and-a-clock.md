# Four refusals and a clock

**Where we are.** The client from lesson 3 refuses servers that it cannot verify. Sooner or later it will refuse yours, probably at an inconvenient time. This lesson shows the four reasons, how to tell them apart, and why a Pi 4B can hit one of them every time it is switched on.

## Four questions, four ways to say no

For every certificate, the client asks the same things. Imagine a border officer with a passport in hand: Which office issued it? Has it been altered? Is it valid today? Does it belong to this person?

| Reason | What OpenSSL says | Where to look |
|---|---|---|
| wrong authority | `unable to get local issuer certificate` | your CA file, or an intermediate certificate that the server forgot |
| wrong authority, but the server sent its CA along | `self-signed certificate in certificate chain` | the same |
| wrong name | `hostname mismatch` or `IP address mismatch` | the name you connect to, and the SAN |
| too late | `certificate has expired` | the server's renewal, or **your clock** |
| too early | `certificate is not yet valid` | almost always **your clock** |

The message is worth more than the exit code. A device that logs only "TLS failed" sends you on a trip with a laptop. One that logs the reason tells you what to bring.

## See it in C++

You don't need four servers to see all of this. `demos/judge.cpp` calls the part of OpenSSL that decides, `X509_verify_cert`, without any network. It has one more parameter that real life does not offer: what time it is.

```cpp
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
```

- `Owned<T>` is a `unique_ptr` with the custom deleter from lesson 2, now for four types. One of them is `FILE*`: the trick works for any C library.
- `verdict` gets everything that the decision depends on: the certificate, the authority, the wanted name and the time. Nothing else counts.
- `"ssl_server"` selects the rules for server certificates. A certificate that was made only for clients would be refused.
- `X509_VERIFY_PARAM_set_time` replaces the system's clock for this one check. We use it to *ask* what would happen. A device must never use it to get past a check.

## Run it

```text
$ ./tools/make_test_certs.sh /tmp/certs
$ ./build/m16/judge /tmp/certs
good certificate:       welcome
another CA trusted:     unable to get local issuer certificate
issued to someone else: hostname mismatch
ended in 2020:          certificate has expired

The good one again, but our clock is wrong:
it says 1 January 1970: certificate is not yet valid
it says 1 January 2025: certificate is not yet valid
it is 20 years ahead:   certificate has expired
```

The last three lines are the same certificate as the first. Nothing is wrong with it, with the server or with the network.

## The Pi has no clock of its own

A PC has a small battery on its board. It keeps a clock running while the machine is off. The Pi 4B has neither the battery nor the clock.

> **Pi 4B limit:** There is no battery-backed clock on a Pi 4B. While the power is off, time stands still for it.

So how does it know the date after power-on? Linux starts counting in 1970. Early in the boot, the time service moves the clock forward to the last time it wrote to the SD card, or, on a fresh system, to a date that was built into the software. Then it asks a time server on the network. That protocol is called **NTP**, Network Time Protocol. When the answer comes, the clock jumps to the right time.

```text
 power off for 3 weeks    power on
 --------|...................|--------------------->
         |                   |            |
         last saved time     clock says   NTP answers,
         Dec 1, 10:00        Dec 1, 10:00 clock says
                                          Dec 22, 16:40
                             |<---------->|
                              every date check
                              is unreliable here
```

In the gap, the clock is behind. What happens to your TLS client depends on the certificate:

- It was issued last month: it is accepted, by luck.
- It was renewed while the Pi was off: `not yet valid`. Public certificates are renewed every few weeks or months, so this does happen.
- It expired while the Pi was off: it is **accepted**, although it should not be. An old clock brings dead certificates back to life.

The third case is why "it worked" proves nothing before the clock is set.

What should the device do? Compare the ideas that come to mind:

| Idea | Verdict |
|---|---|
| skip the check until the clock is right | no. An attacker needs only to cut the power |
| treat "not yet valid" as good enough | no. The date is then never really checked after a boot |
| give the certificates a hundred years | no. A stolen key would then be good for a hundred years |
| wait for the clock, then connect | yes |

Waiting costs a few seconds. NTP itself does not use certificates, so there is no circle in which one waits for the other. NTP answers can be forged by somebody on the path, and then a certificate may look expired or not. The forger still cannot make a certificate with your name on it.

## Has the clock been set?

The kernel knows. `demos/clock_ready.cpp` asks it:

```cpp
// Has the network set our clock yet? A Pi 4B has no battery-backed clock, so after power-on the
// answer is no for a while.
//   clock_ready [SECONDS]        waits up to that long, default 0
#include <sys/timex.h>

#include <chrono>
#include <ctime>
#include <iostream>
#include <thread>

#include "nk/error.hpp"

using namespace std::chrono_literals;

// The kernel keeps an estimate of how wrong the clock may be. It grows all the time, and the
// time service shrinks it after each successful look at a time server. 16 seconds means
// "nobody has set this clock". timedatectl uses the same rule.
bool clock_is_set() {
  timex state{};   // modes = 0: only ask, change nothing. Needs no special rights.
  if (::adjtimex(&state) < 0) nk::throw_errno("adjtimex");
  return state.maxerror < 16'000'000;   // microseconds
}

int main(int argc, char** argv) {
  try {
    const std::chrono::seconds limit(argc > 1 ? std::stoi(argv[1]) : 0);
    const auto start = std::chrono::steady_clock::now();   // not the clock that is about to jump
    while (true) {
      const bool set = clock_is_set();
      const std::time_t now = std::time(nullptr);
      std::cout << (set ? "clock is set:     " : "clock is NOT set: ") << std::ctime(&now) << std::flush;
      if (set) return 0;
      if (std::chrono::steady_clock::now() - start >= limit) return 1;
      std::this_thread::sleep_for(1s);
    }
  } catch (const std::exception& problem) {
    std::cerr << "clock_ready: " << problem.what() << "\n";
    return 2;
  }
}
```

`adjtimex` is the system call that time services use to steer the clock. With `modes = 0` it only reports, and any user may call it. We measure our own patience with `steady_clock`, the monotonic clock from module 14. The wall clock is the one that is about to jump.

Note what the kernel does *not* know: whether the time is right. When any program sets the clock directly, as `date -s` does, the kernel puts its estimate back to 16 seconds. Only a time service brings it down again. So a clock that you set by hand counts as not set, even if you hit the exact second.

This run was in a test machine that has no time service, so the answer stays no:

```text
$ ./build/m16/clock_ready 1; echo "exit code $?"
clock is NOT set: Thu Dec 24 07:51:00 2026
clock is NOT set: Thu Dec 24 07:51:01 2026
exit code 1
```

Expected on the Pi, once it has been online for a minute:

```text
$ ./build/m16/clock_ready
clock is set:     Thu Dec 24 12:51:00 2026
$ timedatectl show -p NTPSynchronized
NTPSynchronized=yes
```

Both answers come from the same number in the kernel.

> **On the bench:** Cause the problem on purpose. This needs `sudo`, and it is safe: the last command repairs everything. While the time service is off, the wrong date stays.

```text
$ sudo timedatectl set-ntp false
$ sudo date -s "2025-01-01"
$ ./build/m16/clock_ready
$ ./build/m16/first_tls example.com 443
$ sudo timedatectl set-ntp true
```

You should see `clock is NOT set`, and then `certificate refused: certificate is not yet valid`. Wait a few seconds after the last command and try both programs again.

## Which LED?

A failed check and a missing network are different news, and a device should show the difference. This module uses these signs, in line with module 14:

| LEDs | Meaning | Should the device try again? |
|---|---|---|
| yellow | checking, or waiting for the clock | it is already doing so |
| green | the other end has proved who it is | no need |
| red | certificate refused | only slowly: a human has to look |
| red and yellow | no network, no answer | yes, with backoff |

## Check yourself

1. Your Pi was in a drawer for a year. It starts without a network cable. What time does it show?

<details><summary>Answer</summary>About the time at which it was last running. Nobody can tell it that a year has passed.</details>

2. The log says `IP address mismatch`. The program connects to `192.168.1.20`, and the SAN contains only `DNS:sentinel.local`. What are the two honest repairs?

<details><summary>Answer</summary>Connect to <code>sentinel.local</code>, or issue a new certificate whose SAN includes the address.</details>

3. Why does `clock_ready` not compare the year with 2026?

<details><summary>Answer</summary>After a boot, the clock usually shows the last saved time. That is a believable date, and it can still be weeks wrong.</details>

## Recap

- The message tells you what to repair: authority, name, certificate dates, or your own clock.
- After power-on, a Pi 4B's clock is behind until NTP sets it. Wait for that before you judge a certificate.
- Red means "do not trust", red and yellow means "could not ask".

The handshake is now as strict as it should be. What remains is the time after it: reading, ending, and letting the server ask who *you* are.
