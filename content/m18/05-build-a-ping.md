# Build a ping

**Where we are.** You can read an ICMP message and you know how its checksum works. So far you have only listened. Now you write an echo request byte by byte, send it to a real machine, and find your own bytes in the answer.

## Calling into a valley

Shout "hello 1" into a valley and count the seconds. If "hello 1" comes back, there is a wall, and you know how far away it is. If you shout several times, you need the number, because otherwise you cannot tell which shout has returned.

A ping is that shout. The other machine sends back an exact copy of your data. `seq` is the number of the shout. `id` tells your shouts apart from those of somebody else in the same valley.

```text
  your program                      the other machine
     |                                     |
     | type 8, id 7, seq 1, "sentinel" --> |
     |                                     |  its KERNEL
     | <-- type 0, id 7, seq 1, "sentinel" |  answers
     |                                     |
```

The answer comes from the other side's kernel. No program has to run there. That is why ping tells you "the machine is alive", and not "the service works".

> **Safety:** Ping your own machines: the laptop, the router, the Pi. One ping per second is polite. Do not send pings in a fast loop, and do not work through address ranges that are not yours. To the owner, that looks like the beginning of an attack.

## Two kinds of socket for one job

A ping needs an ICMP socket, and Linux offers two:

| | `SOCK_DGRAM` | `SOCK_RAW` |
|---|---|---|
| Who may open it | groups named in a kernel setting | root or `CAP_NET_RAW` |
| `id` in your request | the kernel **replaces** it | stays as you wrote it |
| Checksum | the kernel computes it | you compute it |
| You receive | only replies to your own requests | every ICMP message that reaches the machine |
| What you receive starts with | the ICMP header | the **IPv4** header |

Both are created with `socket(AF_INET, …, IPPROTO_ICMP)`. The first kind was made so that a simple ping needs no special rights. The kernel keeps control over the fields that could harm others.

Look at the last two rows again. A program written for one kind misreads the messages of the other kind. If you treat a raw message as ICMP, you find the type in the byte `45`, which is the start of an IPv4 header.

Who may open the first kind? The kernel has settings that you can read and change while it runs, and the tool for them is `sysctl`. Give it the name of a setting, and it prints the value. Reading needs no `sudo`:

```text
$ sysctl net.ipv4.ping_group_range
net.ipv4.ping_group_range = 0 2147483647
```

This is a range of group numbers. `0 2147483647` means everybody. If you see `1 0`, the range is empty and means nobody. On Debian 13 the package `linux-sysctl-defaults` opens it; install that package if your Pi says `1 0`, and restart the Pi so that the new setting is loaded.

netkit's `icmp_socket()` tries `SOCK_DGRAM` first, and falls back to `SOCK_RAW` only if it must. This is the same thought as in lesson 1: ask for the smaller permission first. Because you may get either one, you have to ask which one it is:

```cpp
int type = 0;
socklen_t length = sizeof type;
::getsockopt(fd, SOL_SOCKET, SO_TYPE, &type, &length);   // SOCK_DGRAM or SOCK_RAW
```

You used `getsockopt` in module 14 to read `SO_ERROR`. It works the same way for `SO_TYPE`, the kind of the socket.

## See it in C++

`demos/one_ping.cpp` uses the kind without privileges, and shows what the kernel changes:

```cpp
// Sends one ping without any privileges, and compares what we wrote with what comes back.
#include <netinet/in.h>
#include <sys/socket.h>

#include <cerrno>
#include <chrono>
#include <iomanip>
#include <iostream>
#include <string>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

void show(const std::string& title, nk::ByteView message) {
  std::cout << title << "\n" << nk::hexdump(message);
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: one_ping IPV4-ADDRESS\n";
    return 2;
  }
  try {
    const auto targets = nk::resolve(argv[1], 0, SOCK_DGRAM);
    if (targets.front().family() != AF_INET) {
      std::cerr << "one_ping: IPv4 only\n";
      return 2;
    }

    const nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, IPPROTO_ICMP));
    if (!fd) nk::throw_errno("ping socket");
    nk::set_io_timeout(fd.get(), std::chrono::seconds(1));

    // type 8, code 0, checksum 0 (wrong on purpose), id 0x1234, seq 1, data
    const nk::Bytes request =
        nk::ByteWriter().u8(8).u8(0).u16(0).u16(0x1234).u16(1).text("sentinel").take();
    show("we wrote:", request);

    const auto start = std::chrono::steady_clock::now();
    if (::sendto(fd.get(), request.data(), request.size(), 0, targets.front().data(),
                 targets.front().length) < 0) {
      nk::throw_errno("sendto");
    }

    nk::Bytes reply(1500);
    const ssize_t size = ::recv(fd.get(), reply.data(), reply.size(), 0);
    if (size < 0 && errno == EAGAIN) {
      std::cout << "no answer within one second\n";
      return 1;
    }
    if (size < 0) nk::throw_errno("recv");
    const std::chrono::duration<double, std::milli> elapsed = std::chrono::steady_clock::now() - start;

    reply.resize(static_cast<std::size_t>(size));
    show("came back:", reply);
    std::cout << std::fixed << std::setprecision(2) << elapsed.count() << " ms\n";
  } catch (const std::exception& problem) {
    std::cerr << "one_ping: " << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `nk::resolve(argv[1], 0, SOCK_DGRAM)` gives us a `sockaddr` for `sendto`. The port is 0, because ICMP has no ports.
- The `ByteWriter` chain is the table from lesson 3: type, code, checksum, id, seq, data. The checksum is 0, and that is wrong on purpose. We want to see who repairs it.
- `set_io_timeout` from module 07 limits the wait to one second. An unanswered ping is a normal result, so `EAGAIN` gets a friendly line and not an exception.
- The clock is `steady_clock`. We measure a duration, and the wall clock may jump.

## Run it

No `sudo` and no `setcap`. In the practice network, to the laptop:

```text
pi@sentinel:~/course/code/build/m18 $ ./one_ping 192.168.1.23
we wrote:
0000  08 00 00 00 12 34 00 01  73 65 6e 74 69 6e 65 6c  |.....4..sentinel|
came back:
0000  00 00 5b a8 f3 a1 00 01  73 65 6e 74 69 6e 65 6c  |..[.....sentinel|
0.05 ms
```

Compare the two lines, field by field:

| Bytes | We wrote | Came back | Why |
|---|---|---|---|
| 0 | `08` | `00` | request became reply |
| 2–3 | `00 00` | `5b a8` | the laptop computed a checksum for its reply |
| 4–5 | `12 34` | `f3 a1` | our kernel put its own id into the request |
| 6–7 | `00 01` | `00 01` | seq is untouched: this is how we recognise our ping |
| 8–15 | `sentinel` | `sentinel` | the echo |

The laptop answered although our checksum was 0. So the kernel had filled in the right one. With `SOCK_RAW` nobody would have done it, and the laptop would have thrown the ping away in silence.

A machine that does not exist:

```text
$ ./one_ping 192.168.1.77
we wrote:
0000  08 00 00 00 12 34 00 01  73 65 6e 74 69 6e 65 6c  |.....4..sentinel|
no answer within one second
```

The time of 0.05 ms belongs to the practice network, which exists only in software. A real cable needs about 0.2 to 1 ms, and Wi-Fi several.

> **Common mistake:** Writing `if (icmp.id == my_id)` and testing it only with `sudo`. There you may get a raw socket and the id is yours. Without privileges the kernel picks the id, the comparison is always false, and every ping seems lost.

## Is it my answer?

`one_ping` takes the first message that arrives. That is good enough for one ping. A program that sends a ping every second has more to check, because the answer to ping 3 may arrive while it waits for ping 4. You know the pattern from modules 10 and 11:

1. Is it an echo reply, type 0?
2. Is it the `seq` that I am waiting for?
3. Only with a raw socket: is it my `id`? On this socket you also see the requests and replies of other programs.
4. If not, go on waiting, but only until the **original** deadline. Somebody else's packets must not make you wait longer.

The ping program in the lab does this. It is finished in your starter folder, and it needs your parser and your checksum to work.

> **Pi 4B limit:** The kernel answers pings without any program. So the Pi replies even if Sentinel has crashed. Never use ping as the only health check of a device. That is why Sentinel reports for itself, with the last will and the keep-alive from module 17.

> **On the bench:** Ping your router with `./one_ping` and the router's address from `ip route`. Then ping the laptop, first through the cable and then over Wi-Fi, ten times each. Which one varies more?

## Check yourself

1. You use a raw socket and read the first byte of an answer as the ICMP type. You always get 69. Why?

<details><summary>Answer</summary>69 is 0x45, the first byte of the IPv4 header. A raw socket delivers it too. Parse the IPv4 header first, then ICMP.</details>

2. A device answers pings, but its web page does not load. Is ping lying?

<details><summary>Answer</summary>No. The kernel answers pings, the web page needs a program. The machine is up and reachable, and the program has a problem.</details>

3. Your raw ping gets no answer from a laptop that answers the normal `ping`. What do you check first?

<details><summary>Answer</summary>The checksum. With a raw socket nobody corrects it for you. Run <code>internet_checksum</code> over your finished message: it must give 0.</details>

## Recap

- An echo reply is a copy of the request with type 0. The other side's kernel sends it.
- `SOCK_DGRAM` needs no privileges, changes the id and delivers ICMP. `SOCK_RAW` needs `CAP_NET_RAW`, changes nothing and delivers the IPv4 header too.
- Match replies by seq, and with a raw socket by id as well, within one fixed deadline.

You have all the parts: a tap, four headers, a checksum and a ping. In the tutorial you turn them round. The Pi will notice when somebody pings it, and the breadboard will show it.
