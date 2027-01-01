# A name and a door

**Where we are.** In module 07 your program called others, and somebody had to be there to take the call. On your own desk that was `nc -l`. Now you change sides: your own program takes the calls. In this lesson it gets a port of its own and opens it. That takes two system calls, and between the two something is missing that surprises many people.

## Before you start

Log in to the Pi, fetch what has changed, and build this module:

```text
pi@sentinel:~ $ git -C ~/course pull
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ cmake -S m08-tcp-servers -B build/m08
pi@sentinel:~/course/code $ cmake --build build/m08 -j2
```

All commands of the lessons run in `~/course/code`. You need a second SSH window again, and sometimes a third. In each new one, type `cd ~/course/code` first. We call them A, B and C. Your server runs in A, and visitors come from B and C. (Lesson 10 needs a fourth, D.) The breadboard stays as it is.

A server keeps its port until it ends. So before you start the next one, stop the last one in window A, with Ctrl-C if the lesson says nothing else.

## The office with a number

In module 06 a machine was a building, and a port was a door in it. Suppose you move in there with a small office. First you go to the caretaker and have a room number put down in your name. From then on nobody else can have it. But your door is still shut. Somebody who comes now finds a locked door. Only when you unlock it can visitors come in.

A server does the same, and the caretaker is the kernel:

| In the building | System call | Afterwards |
|---|---|---|
| get a room number | `bind()` | this address with this port belongs to this socket, and to no other |
| unlock the door | `listen()` | the kernel lets callers in |

> **Key term — bind:** gives a socket an address and a port on *this* machine. `connect` asks "whom do I call?". `bind` says "here I can be reached".

> **Key term — listening socket:** a socket on which `listen()` was called. It never carries data. It is only there so that others can knock.

A client doesn't need any of this. Nobody calls it back, so it doesn't care about its own number.

```text
 server                       client (module 07)
 socket()                     socket()
 bind()     the number
 listen()   the door
                  <---------  connect()
```

## The form, turned round

`bind` takes the same form as `connect`: a `sockaddr_in` with family, port and address (module 07, lesson 2). Only the meaning is turned round. For `connect` you wrote down the address of the other side. For `bind` you write down your own. The byte order is the same, and so is the trap: without `htons`, port 5050 becomes 47635, and nobody complains.

Which number do you take?

| Port | For |
|---|---|
| 1 to 1023 | well-known services. A normal user may not have them |
| 1024 to 32767 | your servers. Take one from here |
| 32768 to 60999 | the kernel hands these out itself (lesson 2) |

## See it in C++

`demos/claim_port.cpp` stops after each of the two calls, so that you can knock at the door in between:

```cpp
// Claims a port, and opens it for visitors one step later. Knock after each step.
//   claim_port PORT            for example: claim_port 5050
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <exception>
#include <iostream>
#include <string>

#include "door.hpp"   // for parse_number
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

void wait_for_enter() {
  std::cout << "  (press Enter)" << std::flush;
  std::cin.get();
}

void claim_and_open(const std::string& port) {
  // Our own address this time, and not the address of somebody we want to call.
  sockaddr_in mine{};
  mine.sin_family = AF_INET;
  mine.sin_port = htons(static_cast<std::uint16_t>(parse_number(port, 1, 65535)));
  mine.sin_addr.s_addr = htonl(INADDR_LOOPBACK);   // 127.0.0.1

  const nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");

  const std::string what = "bind 127.0.0.1:" + port;   // before the call: it may change errno
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0) {
    nk::throw_errno(what);
  }
  std::cout << "port " << port << " is ours, the door is shut";
  wait_for_enter();

  if (::listen(fd.get(), 64) != 0) nk::throw_errno("listen");
  std::cout << "the door is open";
  wait_for_enter();
}  // fd closes the socket here, and the port is free again

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: claim_port PORT\n";
    return 2;
  }
  try {
    claim_and_open(argv[1]);
  } catch (const std::exception& problem) {
    std::cerr << "claim_port: " << problem.what() << "\n";
    return 1;
  }
}
```

- `INADDR_LOOPBACK` is a ready-made number for 127.0.0.1. Only programs on the Pi itself can call then. Lesson 5 is about that choice.
- The text `what` is made before the call, and it names the port. You know the first half of this rule since module 02. The second half is for the person who reads the message at night: "Address already in use" alone doesn't say *which* address.
- The second argument of `listen` is 64. That is the length of a queue, and lesson 3 shows it to you.
- There is no `close`. The brace at the end of `claim_and_open` gives the port back.
- `door.hpp` is the helper file of this module, like `call.hpp` in the last one. Here we only take `parse_number` from it.

## Run it

In window A:

```text
pi@sentinel:~/course/code $ ./build/m08/claim_port 5050
port 5050 is ours, the door is shut  (press Enter)
```

Don't press Enter yet. Knock in window B, and then try to get the same port a second time:

```text
$ nc -v 127.0.0.1 5050
nc: connect to 127.0.0.1 port 5050 (tcp) failed: Connection refused
$ ./build/m08/claim_port 5050
claim_port: bind 127.0.0.1:5050: Address already in use
```

Both answers are right, and together they look strange. The port is taken, and nobody is there. That is the state between `bind` and `listen`: a number, and a locked door.

Now press Enter in window A. It says `the door is open`. Look with `ss` from module 06, and then knock again:

```text
$ ss -tln 'sport = :5050'
State  Recv-Q Send-Q Local Address:Port Peer Address:Port
LISTEN 0      64         127.0.0.1:5050      0.0.0.0:*
$ nc -v 127.0.0.1 5050
Connection to 127.0.0.1 5050 port [tcp/*] succeeded!
^C
```

(`'sport = :5050'` shows only the lines with this port on our side. Before `listen`, the same command shows nothing but the titles.)

If you ask `ss` again after the knock, the 0 has become a 1, although your visitor has gone. Lesson 3 tells you what is waiting there.

Press Enter once more in window A. The program ends, and the next knock is refused again.

Last, try a port that is not for you:

```text
pi@sentinel:~/course/code $ ./build/m08/claim_port 80
claim_port: bind 127.0.0.1:80: Permission denied
```

In C++ you ask for these two errors by their names:

| `errno` | Text | Reason |
|---|---|---|
| `EADDRINUSE` | Address already in use | another socket has this address and port |
| `EACCES` | Permission denied | a port below 1024, and you are a normal user |

> **Common mistake:** Putting `sudo` in front, because then it works. Then a program that talks to strangers may do everything on your Pi. Take a port above 1023.

> **Pi 4B limit:** All your programs draw from the same numbers, and your Pi has nobody who gives them out. If two of them want port 5050 at the same address, the second one doesn't start, and on a device without a screen you read that in a log or not at all. So keep a list of your ports. In this course the LED server of the lab gets 5050 and the temperature desk of the tutorial 5080.

> **On the bench:** What is open on your Pi right now, without your doing? Run `ss -tln`, and find the line that you are logged in through.

## Check yourself

1. A server prints "ready", and every visitor gets "Connection refused". `ss -tln` doesn't show its port. Which call is probably missing?

<details><summary>Answer</summary><code>listen</code>. The port may be claimed all the same. A second program that wants it would get "Address already in use".</details>

2. Your server says it is on port 5050. `ss -tln` shows 47635. What happened?

<details><summary>Answer</summary><code>htons</code> is missing. 5050 is 0x13BA. With the two bytes turned round it is 0xBA13, and that is 47635.</details>

3. Why does a client not call `bind`?

<details><summary>Answer</summary>Nobody has to find it. The other side answers on the connection that the client has opened. The kernel gives it some free port, as the next lesson shows.</details>

## Recap

- `bind` claims an address and a port on your own machine. `listen` opens the door.
- Between the two, the port is taken and every visitor is refused.
- "Address already in use" and "Permission denied" are the two usual answers of `bind`. Say in the message which address it was.

You chose the number 5050 yourself. Sometimes you don't want to choose, and then you have to ask what you got.
