# Your first call

**Where we are.** At the end of module 06 you could follow a reading all the way to a server and back. You sent it with `nc`, by hand. A device has no hands. In this lesson your own C++ program takes the place of one `nc`, and that takes four system calls.

## Before you start

Log in to the Pi, fetch what has changed, and build this module:

```text
pi@sentinel:~ $ git -C ~/course pull
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ cmake -S m07-tcp-clients -B build/m07
pi@sentinel:~/course/code $ cmake --build build/m07 -j2
```

All commands of the lessons run in `~/course/code`. Most of them need a **second SSH window**, because it takes two to talk. In each new window, type `cd ~/course/code` first. We call the windows A and B. A is the other side, and your program runs in B. The breadboard stays as it is until the tutorial.

## Pick up, dial, talk, hang up

Think of an office phone. You pick up the handset, dial a number, talk, and hang up. A program that calls another one does the same:

| Phone | System call | What the kernel does |
|---|---|---|
| pick up the handset | `socket()` | makes one end of a conversation, and gives you a descriptor for it |
| dial | `connect()` | calls the other machine, and waits for its answer |
| talk and listen | `send()`, `recv()` | moves bytes |
| hang up | `close()` | tells the other side that you have finished |

In module 06 you met the word **socket** for one end of a conversation. For your program it is a file descriptor, a small number as in module 01. So your `UniqueFd` from module 02 can own it. When the `UniqueFd` ends, the conversation ends, also after an exception. You need no new code for cleaning up.

> **Key term — client and server:** the client is the side that calls. The server is the side that waits for calls. In this module you write clients, and `nc -l` plays the server. In module 08 you change sides.

## See it in C++

Most demos of this module begin with a call to an IPv4 address. So the call is a function of its own, in `demos/call.hpp`:

```cpp
// One function that calls a program at an IPv4 address and a port. Most demos that call somebody use it.
#pragma once
#include <arpa/inet.h>   // htons(), htonl()
#include <netinet/in.h>  // sockaddr_in
#include <sys/socket.h>  // socket(), connect()

#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

// The whole text must be a number in this range.
inline int parse_number(std::string_view text, int lowest, int highest) {
  int value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, value);
  if (error != std::errc{} || stopped_at != end || value < lowest || value > highest) {
    throw std::invalid_argument("\"" + std::string(text) + "\" is not a number from " +
                                std::to_string(lowest) + " to " + std::to_string(highest));
  }
  return value;
}

inline nk::UniqueFd call(const std::string& ip, const std::string& port) {
  const auto address = nk::Ipv4Addr::parse(ip);
  if (!address) throw std::invalid_argument("\"" + ip + "\" is not an IPv4 address");

  // 1. Whom to call, in the form that the kernel wants.
  sockaddr_in peer{};
  peer.sin_family = AF_INET;
  peer.sin_port = htons(static_cast<std::uint16_t>(parse_number(port, 1, 65535)));
  peer.sin_addr.s_addr = htonl(address->value);

  // 2. A socket is a file descriptor, so UniqueFd can own it.
  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");

  // 3. Call. This waits until the other machine has answered.
  const std::string what = "connect to " + ip + ":" + port;   // before the call: it may change errno
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) != 0) {
    nk::throw_errno(what);
  }
  return fd;
}
```

`parse_number` uses two checks from module 06: the whole text must be a number, and it must lie in the range. The third one is missing on purpose. In an IPv4 address a leading zero is dangerous, because other programs read `010` as 8. A port is always read as a decimal number, so `09000` is 9000 here.

The new part is `call`:

- The **peer** is whoever sits at the other end of a connection. You will meet the word in many error messages.
- `sockaddr_in peer` is a form with three fields: the kind of address, the port, and the IP address. For now, take the lines that fill it in as they are. Lesson 2 opens the form and looks at every byte.
- `socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0)` asks for IPv4 (`AF_INET`) and for TCP (`SOCK_STREAM`). You know the idea of `SOCK_CLOEXEC` from `O_CLOEXEC`: a program that we start later doesn't inherit the conversation.
- `connect(...)` returns 0 if somebody answered, and -1 if not. And it **waits**. Your program stands still until the answer is there.
- The text `what` is made before the call. You know the rule since module 02: making a text may change `errno`.

The program itself is short. `demos/hello_tcp.cpp`:

```cpp
// Calls a program, says one sentence, and hangs up.
//   hello_tcp IP PORT          for example: hello_tcp 127.0.0.1 9000
#include <sys/socket.h>

#include <exception>
#include <iostream>
#include <string>

#include "call.hpp"

void say_hello(const std::string& ip, const std::string& port) {
  const nk::UniqueFd fd = call(ip, port);
  std::cout << "connected, the socket is descriptor " << fd.get() << "\n";

  const std::string greeting = "hello from the Pi\n";
  const ssize_t sent = ::send(fd.get(), greeting.data(), greeting.size(), 0);
  if (sent < 0) nk::throw_errno("send");
  std::cout << "sent " << sent << " bytes\n";
}  // fd closes the socket here, and that ends the conversation

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: hello_tcp IP PORT\n";
    return 2;
  }
  try {
    say_hello(argv[1], argv[2]);
  } catch (const std::exception& problem) {
    std::cerr << "hello_tcp: " << problem.what() << "\n";
    return 1;
  }
}
```

- `send` looks like `write` with one more argument, for flags. It returns how many bytes the kernel took. Lesson 10 is about what that number does *not* say.
- There is no line that hangs up. The closing brace of `say_hello` does it.

## Run it

In window A somebody has to wait:

```text
$ nc -l 9000
```

In window B:

```text
pi@sentinel:~/course/code $ ./build/m07/hello_tcp 127.0.0.1 9000
connected, the socket is descriptor 3
sent 18 bytes
```

Window A prints `hello from the Pi`, and then `nc` ends, because your program has hung up.

Now run it again, without `nc`:

```text
pi@sentinel:~/course/code $ ./build/m07/hello_tcp 127.0.0.1 9000
hello_tcp: connect to 127.0.0.1:9000: Connection refused
```

You know this answer from module 06, lesson 10, and the two others as well. Now they arrive in your program, as values of `errno`:

| `errno` | Text | After | What happened |
|---|---|---|---|
| `ECONNREFUSED` | Connection refused | at once | an answer came back: no. Usually nobody listens at this port |
| `EHOSTUNREACH` | No route to host | about 3 seconds | nobody in your network has this address |
| `ETIMEDOUT` | Connection timed out | more than 2 minutes | silence: something swallowed the call |

We measured the last one in the practice network of module 06, with a router that threw the call away: 134 seconds. So `connect` is patient. If a client seems to hang right after its start, it is probably in there.

## The whole conversation with the kernel

`strace` from module 01 shows the four calls. Start `nc -l 9000` again, and then:

```text
$ strace -e trace=network,close ./build/m07/hello_tcp 127.0.0.1 9000
...
socket(AF_INET, SOCK_STREAM|SOCK_CLOEXEC, IPPROTO_IP) = 3
connect(3, {sa_family=AF_INET, sin_port=htons(9000), sin_addr=inet_addr("127.0.0.1")}, 16) = 0
connected, the socket is descriptor 3
sendto(3, "hello from the Pi\n", 18, 0, NULL, 0) = 18
sent 18 bytes
close(3)                                = 0
+++ exited with 0 +++
```

The first lines, marked by `...`, are the start of the program. The two lines between the calls are its own output. `send` appears as `sendto`, because on this Pi it is only another name for that more general call. And the `close` at the end is your `UniqueFd`.

> **Pi 4B limit:** The Pi has a cable and a radio, and your program names neither. The kernel looks into its route table and picks the way. So the same program works on the bench with a cable, and in a cupboard with Wi-Fi.

> **On the bench:** Call your laptop. Run `nc -l 9000` there (on Windows, `ncat -l 9000` from the free program Nmap), and `./build/m07/hello_tcp LAPTOP-ADDRESS 9000` on the Pi. For the first time, a sentence from your own code crosses the room. If it doesn't work, the error tells you where to begin. "No route to host": check the laptop's address, and whether both are in the same network. "Connection refused": look on the laptop whether `nc` still listens, and at which port. "Connection timed out": no answer came at all. Check the address again, and then the laptop's firewall, which is the usual reason.

## Check yourself

1. Where in `hello_tcp.cpp` does the conversation end?

<details><summary>Answer</summary>At the closing brace of <code>say_hello</code>. There <code>fd</code> goes out of scope, and <code>UniqueFd</code> closes the socket. That also happens if <code>send</code> fails and an exception leaves the function.</details>

2. Your program prints "Connection refused". What do you know, and what do you check first?

<details><summary>Answer</summary>Somebody has answered, so the way there and back works. Look at the other machine with <code>ss -tln</code>: usually the program is missing, listens at another port, or only at 127.0.0.1. If it stands there as it should, ask for a firewall. It can send the same answer (module 06, lesson 10).</details>

3. Why does `call` return a `UniqueFd` and not an `int`?

<details><summary>Answer</summary>So that it is clear who has to close the socket. The <code>UniqueFd</code> moves out to the caller, who then owns it. With an <code>int</code> everybody would have to remember it.</details>

## Recap

- A client makes four calls: `socket`, `connect`, `send` or `recv`, `close`.
- A socket is a descriptor, so `UniqueFd` owns it and hangs up for you.
- `connect` waits for an answer. Refused comes at once, silence takes more than two minutes.

One part of `call` you have taken on trust: the form with the address. A single forgotten word in it calls a stranger.
