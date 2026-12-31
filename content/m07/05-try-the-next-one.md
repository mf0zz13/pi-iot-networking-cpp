# Try the next one

**Where we are.** A name gives you several addresses (lesson 3), and you can keep them (lesson 4). The phone book doesn't promise that all of them work. This lesson calls them one after the other. The loop is short, and it has a trap in it that waits for a bad day.

## When the first line is dead

You call the office, and nobody picks up. You don't conclude that the company has closed. You dial the next number on the list. Only when the last one has failed do you give up, and then you say why.

This is no rare case. On your Pi, `localhost` has two addresses, and IPv6 comes first. If a program listens on IPv4 only, the first call is refused, although the program is there. The same happens with a server that has an IPv6 address, when your provider offers only IPv4.

## The loop, in words

```text
 for each address in the list:
     make a NEW socket, of this address's family
         did not work?  note why, next address
     connect
         worked?        done, keep this socket
         did not work?  note why, close it, next address

 nobody answered:  report the last reason
```

Three points in it need a reason.

**A new socket each time.** The family is fixed when you make a socket, so an IPv6 address needs another one than an IPv4 address. And after a `connect` that failed, the manual says that the state of the socket is unspecified. Throw it away.

**`socket()` can fail, too.** On a system without IPv6 it says "Address family not supported by protocol". That is no reason to stop. It is a failed attempt like any other.

**Note the reason at once.** Now comes the trap.

## Who changes errno behind your back?

Look at this version. It reads well:

```cpp
{
  const nk::UniqueFd fd(::socket(...));
  if (::connect(fd.get(), ...) == 0) return 0;
}                   // fd closes the socket here
return errno;       // too late
```

Between the `connect` that failed and the `return` stands a closing brace. There the destructor of `UniqueFd` calls `close`. You know from module 01 that any later call may change `errno`, also one that succeeds. On Linux `close` rarely does that. So this version passes every test on your desk. And one day a log says `connect: Success`.

The rule is the old one, and new is only that the call is invisible: **copy `errno` while the `UniqueFd` is still alive.**

## See it in C++

`demos/try_each.cpp`:

```cpp
// Calls a name: tries one address after the other, until somebody answers.
//   try_each HOST PORT         for example: try_each localhost 9000
#include <netdb.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstring>
#include <exception>
#include <iostream>
#include <string>

#include "call.hpp"   // for parse_number
#include "nk/unique_fd.hpp"

std::string describe(const addrinfo& entry) {   // from lesson 3
  char host[NI_MAXHOST];
  const int code = ::getnameinfo(entry.ai_addr, entry.ai_addrlen, host, sizeof host,
                                 nullptr, 0, NI_NUMERICHOST);
  return code == 0 ? host : ::gai_strerror(code);
}

// Returns 0 if somebody answered at this address, and otherwise the errno value.
int try_address(const addrinfo& entry) {
  const nk::UniqueFd fd(::socket(entry.ai_family, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) return errno;
  if (::connect(fd.get(), entry.ai_addr, entry.ai_addrlen) == 0) return 0;
  return errno;   // copied before fd closes the socket, because close() may change errno
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: try_each HOST PORT\n";
    return 2;
  }
  try {
    parse_number(argv[2], 1, 65535);   // getaddrinfo would not notice 70000
  } catch (const std::exception& problem) {
    std::cerr << "try_each: " << problem.what() << "\n";
    return 2;
  }

  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_NUMERICSERV;
  addrinfo* list = nullptr;
  const int code = ::getaddrinfo(argv[1], argv[2], &hints, &list);
  if (code != 0) {
    std::cerr << argv[1] << ": " << ::gai_strerror(code) << "\n";
    return 1;
  }

  int last_error = 0;
  bool connected = false;
  for (const addrinfo* entry = list; entry != nullptr && !connected; entry = entry->ai_next) {
    last_error = try_address(*entry);
    connected = last_error == 0;
    std::cout << describe(*entry) << ": " << (connected ? "connected" : std::strerror(last_error)) << "\n";
  }
  ::freeaddrinfo(list);

  if (!connected) {
    std::cerr << "no address of " << argv[1] << " works, the last one said: " << std::strerror(last_error) << "\n";
    return 1;
  }
}
```

- `try_address` does one attempt. `return errno;` copies the number into the return value first, and only then does `fd` close the socket. In that order it is safe.
- `entry.ai_family` goes into `socket`, and `ai_addr` with `ai_addrlen` into `connect`. No cast, no `htons`: the list holds finished forms.
- `parse_number` stands in front of the lookup, for the reason from lesson 4. Here a port that is too large would even call somebody: 74536 becomes 9000.
- The loop ends at the first success, because of `&& !connected`.
- `last_error` keeps the reason of the last attempt. If you want to throw it, put it back first. `throw_errno` reads `errno`, so the order is: make the text, set `errno = last_error;`, call `throw_errno(text)`.

In this demo the connection is closed again at once, because `fd` lives only inside `try_address`. In the lab your function gives it to the caller.

## Run it

In window A, listen on IPv4 only. `-4` does that:

```text
$ nc -4 -l 9000
```

In window B:

```text
pi@sentinel:~/course/code $ ./build/m07/try_each localhost 9000
::1: Connection refused
127.0.0.1: connected
```

A client that tries only the first address would now report "Connection refused", for a service that is running. And without `nc`:

```text
pi@sentinel:~/course/code $ ./build/m07/try_each localhost 9000
::1: Connection refused
127.0.0.1: Connection refused
no address of localhost works, the last one said: Connection refused
```

> **Common mistake:** Taking `list` and never looking at `ai_next`. It works at home, it works with every numeric address, and it fails at the customer whose network has IPv6 on paper only.

> **Pi 4B limit:** Each attempt can take its time. An address in your own network that nobody has costs about 3 seconds, and one that swallows calls costs more than 2 minutes (lesson 1). All of them together are the longest time for which your device can stand still in here. In module 14 you give each call a limit.

> **On the bench:** Run `try_each` with the name of your Pi and port 22: `./build/m07/try_each sentinel.local 22`. SSH listens there. How many addresses were tried, and which one answered? Then try the name with port 9000, where nobody listens.

## Check yourself

1. A name has three addresses. The first refuses, and the second answers. How many sockets has the loop made, and how many are open afterwards?

<details><summary>Answer</summary>Two were made. In a function that returns the connection, one is open: the second. The first was closed at the end of its attempt. The third address was never tried.</details>

2. Which error should you report if the first address says "Network is unreachable" and the last one "Connection refused"?

<details><summary>Answer</summary>Our loop reports the last one, "Connection refused". It is one rule that everybody can remember. If you need all of them, write each one into the log, as the demo does.</details>

3. Why does it not help to write `int error = errno;` in the line *behind* the closing brace?

<details><summary>Answer</summary>The destructor has already run at the brace, and <code>close</code> may have changed <code>errno</code>. The copy has to be made while the <code>UniqueFd</code> still exists.</details>

## Recap

- Call the addresses in the order of the list, with a new socket for each.
- A `socket()` that fails is a failed attempt, and not the end.
- A destructor can change `errno`. Copy it before the closing brace.

You get through to everybody who has a name. Until now you have only talked. In the next lesson you listen, and what you hear doesn't look like what was said.
