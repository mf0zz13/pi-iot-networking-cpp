# Your first connection: socket, address, connect

**Where we are.** In module 06 you used `nc` to make two programs talk, and you learned what an IP address and a port are. In this lesson your own C++ program takes the place of one `nc`. That leaves one question open: how does a program tell the kernel "connect me to 192.168.1.20, port 5000"?

## The idea: a telephone made of a file descriptor

Think of an office phone. You pick up the handset, you dial a number, you talk, you hang up. A TCP client does the same four things, and each one is a system call:

| Phone | System call | What the kernel does |
|---|---|---|
| pick up the handset | `socket()` | creates an unconnected endpoint, gives you a descriptor |
| dial | `connect()` | contacts the other machine and waits for its answer |
| talk and listen | `send()`, `recv()` | moves bytes |
| hang up | `close()` | tells the other side that you are done |

> **Key term — socket:** one end of a network conversation, managed by the kernel. Your program holds it as a file descriptor, the same kind of small integer you met in module 01.

Because a socket is a descriptor, your `UniqueFd` from module 02 can own it. When the `UniqueFd` goes out of scope, the connection is closed. You need no new clean-up code.

The side that dials is the **client**. The side that waits for calls is the **server**. You write clients in this module. For the other side you use `nc -l`, and in module 08 you write servers yourself.

## Writing the number down: the sockaddr family

`connect()` has to work for IPv4, for IPv6, and for kinds of networks that you will never use. Their addresses have different sizes. The socket API was designed in C, which has no base classes, so it uses a trick: there is one struct per kind of address, and every one of them starts with a field that says which kind it is.

```text
 sockaddr       "some address"       [family][ ...?... ]
                      ^
     cast to this when you call connect()
                      |
 sockaddr_in     IPv4, 16 bytes      [family][port][ip]
 sockaddr_in6    IPv6, 28 bytes      [family][port]...[ip]
 sockaddr_storage  room for any      [family][ ...128... ]
```

You fill in the specific struct. Then you hand `connect()` a pointer to it, cast to the general type `sockaddr*`, together with the real size. The kernel looks at the family first and then knows how to read the rest. In module 03 you did something similar with `OutputPin`: the caller sees a general type, and behind it is a specific one. Here you do by hand what the compiler did there.

Module 04 told you not to cast structs to bytes and back. This is the exception. The layout of these structs is defined by the kernel you are calling, and the message never leaves the machine in this form.

Three fields matter in a `sockaddr_in`:

| Field | Meaning | Byte order |
|---|---|---|
| `sin_family` | `AF_INET`, meaning IPv4 | the CPU's own |
| `sin_port` | the port | network order: use `htons()` |
| `sin_addr.s_addr` | the IPv4 address | network order: use `htonl()` |

`htons` means "host to network, short": it takes a 16-bit number in your CPU's order and returns it in big-endian order. `htonl` does the same for 32 bits. `ntohs` and `ntohl` go the other way. They are the ready-made versions of the shifting you did in module 04.

> **Common mistake:** Forgetting `htons`. The program compiles, and `connect` tries port 34835 instead of 5000, because 0x1388 with its bytes swapped is 0x8813. You see "Connection refused" and suspect the network.

## See it in C++

`m07-tcp-clients/demos/hello_tcp.cpp`:

```cpp
// The smallest TCP client: connect to one numeric address, say hello, hang up.
//   hello_tcp IP PORT          for example: hello_tcp 127.0.0.1 5000
#include <arpa/inet.h>   // htons(), htonl()
#include <netinet/in.h>  // sockaddr_in
#include <sys/socket.h>  // socket(), connect(), send()

#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

void say_hello(nk::Ipv4Addr ip, std::uint16_t port) {
  // 1. Ask the kernel for a socket. It is a file descriptor, so UniqueFd can own it.
  const nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  std::cout << "socket() gave us descriptor " << fd.get() << "\n";

  // 2. Write down who to call, in the form the kernel expects.
  sockaddr_in peer{};
  peer.sin_family = AF_INET;
  peer.sin_port = htons(port);
  peer.sin_addr.s_addr = htonl(ip.value);
  std::cout << "the address as bytes:\n"
            << nk::hexdump({reinterpret_cast<const std::uint8_t*>(&peer), sizeof peer});

  // 3. Call. This waits until the other side answers or refuses.
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) != 0) {
    nk::throw_errno("connect to " + ip.to_string() + ":" + std::to_string(port));
  }
  std::cout << "connected\n";

  // 4. Talk.
  const std::string greeting = "hello from the Pi\n";
  const ssize_t sent = ::send(fd.get(), greeting.data(), greeting.size(), 0);
  if (sent < 0) nk::throw_errno("send");
  std::cout << "sent " << sent << " bytes\n";
}  // 5. UniqueFd closes the descriptor here, and that ends the connection.

int main(int argc, char** argv) {
  const auto ip = argc == 3 ? nk::Ipv4Addr::parse(argv[1]) : std::nullopt;
  if (!ip) {
    std::cerr << "usage: hello_tcp IP PORT\n";
    return 2;
  }
  try {
    say_hello(*ip, static_cast<std::uint16_t>(std::stoi(argv[2])));
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0)`. `AF_INET` asks for IPv4 and `SOCK_STREAM` for TCP. `SOCK_CLOEXEC` means: if this program ever starts another program, that one does not inherit the connection. There is no reason to leave it out.
- `sockaddr_in peer{};` The braces set every byte to zero. The struct contains unused padding, and it should not hold leftovers from the stack.
- `htonl(ip.value)`. Your `Ipv4Addr` from module 06 stores the address in host order on purpose. This is the moment to convert it.
- `connect(...)` returns 0 on success and -1 on failure, like every system call you know. It also **waits**. Your program stands still until the other machine has answered. On your home network that takes about a millisecond.
- `send` looks like `write` with one more argument, for flags. It returns how many bytes the kernel accepted. Here we only print that number. Lesson 5 is about what it really means.

## Run it

You need two terminals on the Pi, so open a second SSH session. Terminal A plays the other side:

```text
pi@sentinel:~ $ nc -l 5000
```

If `nc` is missing, install it with `sudo apt install -y netcat-openbsd`. Ports above 1023 need no `sudo`.

In terminal B:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ g++ -std=c++20 -Wall -Wextra -Inetkit/include \
    m07-tcp-clients/demos/hello_tcp.cpp -o /tmp/hello_tcp
pi@sentinel:~/course/code $ /tmp/hello_tcp 127.0.0.1 5000
socket() gave us descriptor 3
the address as bytes:
0000  02 00 13 88 7f 00 00 01  00 00 00 00 00 00 00 00  |................|
connected
sent 18 bytes
```

Terminal A prints `hello from the Pi`, and then `nc` ends, because your program hung up.

Read the hexdump with the table above. `02 00` is the family: `AF_INET` is 2, stored in the CPU's little-endian order. `13 88` is 5000 in network order. `7f 00 00 01` is 127.0.0.1, the address that always means "this same machine". The last eight bytes are padding.

Now run the same command again, without `nc` waiting. After the hexdump you get:

```text
connect to 127.0.0.1:5000: Connection refused
```

This is a useful error. The machine is there and it answered, but no program is listening on that port.

| `connect` says | What happened |
|---|---|
| Connection refused | the machine answered: nobody listens on this port |
| No route to host, after about three seconds | your own network was asked (ARP, module 06), and nobody has this address, or that machine is off |
| nothing for about two minutes, then "Connection timed out" | the call went out and no answer came: a firewall drops it, or a machine far away is off |

`strace` shows how short the conversation with the kernel is:

```text
pi@sentinel:~/course/code $ strace -e trace=network,close /tmp/hello_tcp 127.0.0.1 5000
socket(AF_INET, SOCK_STREAM|SOCK_CLOEXEC, IPPROTO_IP) = 3
connect(3, {sa_family=AF_INET, sin_port=htons(5000), sin_addr=inet_addr("127.0.0.1")}, 16) = 0
sendto(3, "hello from the Pi\n", 18, 0, NULL, 0) = 18
close(3)                                = 0
```

(Other lines are left out here.) On Linux, `send` is a thin wrapper around a more general system call named `sendto`, which is why that name appears. The `close` at the end is your `UniqueFd`.

> **On the bench:** Leave the breadboard connected as you wired it in module 05. The LEDs come back in the tutorial, where they show the state of the connection.

## Check yourself

1. Why does `connect` take the size of the address as its third argument?

<details><summary>Answer</summary>It receives a <code>sockaddr*</code>, which can point to structs of different sizes: 16 bytes for IPv4, 28 for IPv6. The pointer alone does not say how much memory is valid.</details>

2. A `sockaddr_in` starts with the bytes `02 00 1f 90`. Which port is that?

<details><summary>Answer</summary><code>1f 90</code> in network order is 0x1F90 = 8080. The first two bytes are the family.</details>

3. Where in `hello_tcp.cpp` is the connection closed?

<details><summary>Answer</summary>At the closing brace of <code>say_hello</code>. The <code>UniqueFd</code> goes out of scope and closes the descriptor, also when an exception leaves the function.</details>

## Recap

- A TCP client is `socket`, `connect`, `send`/`recv`, `close`, all on one file descriptor.
- An address is a struct that starts with its family. Port and IP go into it in network byte order.
- "Connection refused" is an answer. Silence is a different problem.

Your program can only dial numbers so far. Next you teach it names, and find out that one name can have several numbers.
