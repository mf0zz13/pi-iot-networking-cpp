# Any free port

**Where we are.** In lesson 1 you claimed a port with a number of your choice. If somebody else has it, your program doesn't start. For a service that others must find, that is right. For a test that runs twenty times a day, it is a nuisance. This lesson lets the kernel choose.

## The number from the machine

At the counter for parcels you draw a number from a machine. You don't care which one it is. It only has to be yours alone. But then you have to *look* at it, because nobody announces what you have drawn.

The kernel has such a machine. If you ask `bind` for port **0**, you get any port that is free at this moment. 0 itself is not a real port. It means "you choose".

> **Key term — ephemeral port:** a port that the kernel picks from its own range, for as long as the socket lives. On the Pi the range is 32768 to 60999.

You have been using them all along. Every client from module 07 got one at its `connect`. That was the high number in lines such as `127.0.0.1:50920`.

That is also why your own servers should stay below 32768. Otherwise some outgoing call may already sit on your number when the server starts.

## Look at what you have drawn

The call is `getsockname()`: "what is the name of this socket?" A name, here, is an address and a port. It works like the address calls that you know. You offer room and say how much, and the kernel fills it in and says how much it has used:

```text
 before:  storage [      empty      ]   length 128
 after:   storage [family|port|ip   ]   length 16
```

The length is used in **both** directions. If you forget to set it, it is 0. Then the kernel thinks that there is no room, and writes nothing. There is no error, and your port is 0.

## See it in C++

`demos/free_port.cpp` opens two doors with port 0, calls one of them, and asks every socket for its name. `SocketAddress` is the type from your lab in module 07, a storage and a length:

```cpp
// Lets the kernel choose the ports, and asks which ones it has chosen.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <exception>
#include <iostream>

#include "nk/address.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd new_socket() {
  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  return fd;
}

// The address and the port on our side of a socket.
nk::SocketAddress own_address(int fd) {
  nk::SocketAddress address;
  address.length = sizeof address.storage;   // in: the room there is. out: the room in use
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&address.storage), &address.length) != 0) {
    nk::throw_errno("getsockname");
  }
  return address;
}

nk::UniqueFd open_any_door() {
  nk::UniqueFd fd = new_socket();
  sockaddr_in mine{};
  mine.sin_family = AF_INET;
  mine.sin_port = htons(0);   // 0 = "kernel, you choose"
  mine.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0) {
    nk::throw_errno("bind to any port");
  }
  if (::listen(fd.get(), 64) != 0) nk::throw_errno("listen");
  return fd;
}

int main() {
  try {
    const nk::UniqueFd first = open_any_door();
    const nk::UniqueFd second = open_any_door();
    const nk::SocketAddress door = own_address(first.get());
    std::cout << "first door:               " << door.to_string() << "\n";
    std::cout << "second door:              " << own_address(second.get()).to_string() << "\n";

    const nk::UniqueFd caller = new_socket();
    std::cout << "caller, before connect:   " << own_address(caller.get()).to_string() << "\n";
    if (::connect(caller.get(), door.data(), door.length) != 0) nk::throw_errno("connect");
    std::cout << "caller, after connect:    " << own_address(caller.get()).to_string() << "\n";

    const nk::UniqueFd careless = new_socket();
    if (::listen(careless.get(), 64) != 0) nk::throw_errno("listen");   // and no bind before it
    std::cout << "listen without bind:      " << own_address(careless.get()).to_string() << "\n";
  } catch (const std::exception& problem) {
    std::cerr << "free_port: " << problem.what() << "\n";
    return 1;
  }
}
```

- `own_address` is the pattern to remember: set the length to all the room there is, call, use the result. In the lab you write it as `local_port`.
- `open_any_door` differs from lesson 1 in one number, `htons(0)`. (0 is the same in every byte order. We write `htons` all the same, so that nobody has to wonder.)
- `door.data()` and `door.length` go straight into `connect`. What `getsockname` gives you is a complete form.
- At the end there is a careless socket. It calls `listen` and has never called `bind`.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m08/free_port
first door:               127.0.0.1:50823
second door:              127.0.0.1:59295
caller, before connect:   0.0.0.0:0
caller, after connect:    127.0.0.1:39270
listen without bind:      0.0.0.0:45121
```

Your numbers will be different, and different again next time.

- The two doors asked for the same thing and got two ports. So two tests can never fight over a number.
- The caller has no name at first. At `connect` the kernel gave it both, a port and the address that fits the way to the door.
- The last line is a trap. `listen` without `bind` is **no error**. The kernel chooses a port *and* the address `0.0.0.0`. You know that one from module 06: a door that everybody in your network can knock at. Nobody wanted that, and nobody was told. (Our program ends at once, and the door with it.)

> **Common mistake:** Using port 0 for a real server, because it works as long as any port of the range is free. That is nearly always, but no client knows where to call. Port 0 is for tests, and for programs that tell their partner the number in some other way.

> **Pi 4B limit:** The range has 28,232 numbers, and it is shared by everything on the Pi. That sounds like a lot. But a program that makes a new call for each reading and forgets to close it runs out of descriptors long before. The limit is often 1024, and `ulimit -Sn` shows yours (module 02).

> **On the bench:** Look at the range of your Pi: `cat /proc/sys/net/ipv4/ip_local_port_range`. Then start `nc -l 127.0.0.1 9000` in one window and `nc 127.0.0.1 9000` in another. Find both ends with `ss -tn`. Which of the two ports did the kernel choose?

## Check yourself

1. A test opens a server on port 0 and then connects to port 0. What is missing in between?

<details><summary>Answer</summary>The question to the kernel. <code>getsockname</code> says which port it really is, and the test has to connect to that one.</details>

2. `getsockname` returns 0, "all went well", and the port that you read is 0 as well. What do you check first?

<details><summary>Answer</summary>Whether the length was set before the call. With a length of 0 the kernel has no room to write into, and that is no error for it.</details>

3. Somebody deletes the line with `bind` by accident, and the server still starts. Who can reach it now?

<details><summary>Answer</summary>Everybody who can reach the Pi, on a port that nobody knows. <code>listen</code> has chosen <code>0.0.0.0</code> and an ephemeral port.</details>

## Recap

- Port 0 means "choose for me", and `getsockname` tells you the result.
- Set the length before the call. It goes in as "room" and comes out as "used".
- Clients get their port in the same way, at `connect`.

You have a door with a number. You also know how to unlock it. Now visitors come, and nobody is at the desk. What do they see?
