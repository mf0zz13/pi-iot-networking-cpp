# Claim a port: bind and listen

**Where we are.** In module 07 your program called somebody: it looked up an address, connected, and exchanged bytes. Somebody else, usually `nc -l`, had to be waiting at the other end. In this module your own program does the waiting. This lesson covers the first half of that: how a program claims a port and tells the kernel to take calls for it.

## A shop with a front door

A client is a customer. It leaves the house, walks to a known address, does its business and goes home. A server is the shop. It does three things before the first customer arrives:

1. It rents the unit, so that nobody else can use that address.
2. It opens the door.
3. It waits at the counter.

In C++ those steps are `bind()`, `listen()` and `accept()`. This lesson does the first two and deliberately leaves out the third, because the kernel does more on its own than most people expect.

## The two paths, side by side

Both sides begin with the same `socket()` call. After that they part:

```text
   server                          client
   ------                          ------
   socket()                        socket()
   bind()    claim 127.0.0.1:5050
   listen()  open the door
      |      <------------------   connect()
   accept()  one visitor               |
      |                                |
   recv()/send()  <---------->    send()/recv()
      |                                |
   close()                         close()
```

A client does not call `bind()`, because it does not care which port it speaks from. The kernel picks one when it connects. A server does care: clients must know the number before they can call.

> **Key term — bind:** gives a socket an address and port on *this* machine. It answers "where can I be reached?", while `connect()` answers "whom do I want to reach?".

> **Key term — listening socket:** a socket on which `listen()` was called. It never carries data. Its only job is to receive new connections.

### Which port?

| Range | Who uses it | On the Pi |
|---|---|---|
| 0 | nobody; as a request it means "pick a free one for me" | useful in tests |
| 1–1023 | well-known services: SSH 22, HTTP 80 | needs root |
| 1024–32767 | your own servers | pick from here |
| 32768–60999 | the kernel, for outgoing connections | avoid: may be taken |

The last group are the **ephemeral ports**: short-lived numbers that the kernel hands out by itself. When a client connects without calling `bind()`, its port comes from there. When a server binds port 0, it gets a free one from there too. That is ideal for automatic tests. Two test runs can never fight over a number, because neither of them chose it.

If you bind port 0, you have to ask afterwards what you got. The call is `getsockname()`: "what is the name of this socket?", where "name" means address and port.

### The waiting room

After `listen()` the *kernel* accepts connections for you, even while your program is busy elsewhere. It completes the TCP greeting with each client and puts the finished connection in a queue. Your program will collect it later.

> **Key term — backlog:** the second argument of `listen()`. It limits how many finished connections may wait in the queue before your program collects them.

So a client can connect successfully, and even send data, to a program that has not looked at it yet. You will see that happen in a moment. It matters a great deal in lesson 5.

## See it in C++

This is `m08-tcp-servers/demos/open_door.cpp`. It rents the unit, opens the door, and then ignores everybody.

```cpp
// Claims a port and lets clients queue up, but never answers them.
//   open_door [port] [backlog]
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <iostream>
#include <string>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  try {
    const int port = argc > 1 ? std::stoi(argv[1]) : 0;   // 0 = "kernel, you choose"
    const int backlog = argc > 2 ? std::stoi(argv[2]) : 64;

    const nk::UniqueFd listener(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!listener) nk::throw_errno("socket");

    // Our own address this time, not the address of somebody we want to call.
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_port = htons(static_cast<std::uint16_t>(port));
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // 127.0.0.1
    if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) {
      nk::throw_errno("bind");
    }
    if (::listen(listener.get(), backlog) < 0) nk::throw_errno("listen");

    // Ask which port we really got.
    sockaddr_in actual{};
    socklen_t length = sizeof actual;
    if (::getsockname(listener.get(), reinterpret_cast<sockaddr*>(&actual), &length) < 0) {
      nk::throw_errno("getsockname");
    }
    std::cout << "asked for port " << port << ", got port " << ntohs(actual.sin_port) << "\n"
              << "listening; press Enter to stop" << std::endl;
    std::cin.get();
  } catch (const std::exception& problem) {
    std::cerr << "open_door: " << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `sockaddr_in address{};` is the IPv4 member of the address family from module 07. The braces set every field to zero.
- `htons` and `htonl` turn the numbers into network byte order, as in module 04. The Pi stores numbers the other way round. Forget `htons`, and you listen on a completely different port without any error message.
- `INADDR_LOOPBACK` is 127.0.0.1. Only programs on this Pi can call. Lesson 3 is about that choice.
- `reinterpret_cast<const sockaddr*>` is the usual price of the C interface: one function, several address structs. The size tells the kernel how much to read.
- `getsockname` is given a struct to fill and a *pointer* to its size. `ntohs` turns the port back into the Pi's own byte order for printing.

Every call is checked, and each error names its step. When a server does not start, "bind: Address already in use" tells you what to do. "It didn't work" does not.

## Run it

Build the whole module once. Then ask for port 0:

```text
pi@sentinel:~/course/code $ cmake -S m08-tcp-servers -B build/m08
pi@sentinel:~/course/code $ cmake --build build/m08 -j2
pi@sentinel:~/course/code $ ./build/m08/open_door
asked for port 0, got port 38793
listening; press Enter to stop
```

Your number will differ, and it changes with every run. Now try a port below 1024, as the normal user `pi`:

```text
pi@sentinel:~/course/code $ ./build/m08/open_door 80
open_door: bind: Permission denied
```

Do not reach for `sudo`. Choose a higher port. A program that talks to strangers should have as few rights as possible.

Next, the waiting room. Start the program on port 5050 with a backlog of 1:

```text
pi@sentinel:~/course/code $ ./build/m08/open_door 5050 1
```

Open a second SSH window. Start four clients in the background, then look at the sockets:

```text
$ for i in 1 2 3 4; do sleep 60 | nc -v 127.0.0.1 5050 & done
Connection to 127.0.0.1 5050 port [tcp/*] succeeded!
Connection to 127.0.0.1 5050 port [tcp/*] succeeded!
$ ss -ltn 'sport = :5050'
State  Recv-Q Send-Q Local Address:Port Peer Address:Port
LISTEN 2      1          127.0.0.1:5050      0.0.0.0:*
$ ss -tn 'dport = :5050'
State    Recv-Q Send-Q Local Address:Port  Peer Address:Port
ESTAB    0      0          127.0.0.1:59236    127.0.0.1:5050
ESTAB    0      0          127.0.0.1:59240    127.0.0.1:5050
SYN-SENT 0      1          127.0.0.1:59244    127.0.0.1:5050
SYN-SENT 0      1          127.0.0.1:59248    127.0.0.1:5050
```

For a listening socket, `ss` uses its two numbers in a special way: `Recv-Q` is how many connections are waiting, `Send-Q` is the backlog. Two are waiting although we asked for one, because Linux allows one more than the backlog. (Your `ss` may print a last column, `Process`. It is empty here, and this course leaves it out.)

Two clients report success. No C++ code of ours has ever seen them. The other two are in state `SYN-SENT`: they have asked to connect and got no answer. The kernel ignores them while the room is full, and they try again by themselves with growing pauses.

Press Enter in the first window. The door closes, and the two that were still trying get `Connection refused` at their next attempt.

> **Common mistake:** Thinking that the backlog is the maximum number of clients. It limits only those who have connected and have *not yet been accepted*. A server with a backlog of 5 can talk to hundreds.

The rest of the course uses 64. That covers a burst of visitors, and an empty place in the queue costs nothing.

## Check yourself

1. A colleague's server prints "listening on 5050", but `ss -ltn` shows port 47635. What did they forget?
<details><summary>Answer</summary><code>htons</code>. 5050 is 0x13BA. With its two bytes swapped it is 0xBA13, which is 47635.</details>

2. `connect()` succeeded. Does that prove that the server program is working?
<details><summary>Answer</summary>No. It proves that a listening socket exists. The kernel finishes the connection by itself, even if the program behind it hangs.</details>

3. Why do automatic tests bind port 0?
<details><summary>Answer</summary>The kernel then picks a port that is free right now, so two test runs, or a test and a real server, cannot collide. The test asks <code>getsockname()</code> for the number.</details>

## Recap

- `bind()` claims an address and port on your own machine. `listen()` makes the kernel accept connections for it.
- Port 0 means "choose for me", `getsockname()` tells the result, and ports below 1024 need root.
- Finished connections wait in a queue, limited by the backlog, until the program collects them.

The visitors are standing in the waiting room. In the next lesson you call them in, one by one.
