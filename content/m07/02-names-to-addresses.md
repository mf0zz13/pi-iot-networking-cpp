# From names to addresses: getaddrinfo

**Where we are.** In lesson 1 you filled in a `sockaddr_in` by hand, so your client can reach any IPv4 address. But people write `example.com`, not a number, and some machines have an IPv6 address as well. A hand-filled `sockaddr_in` handles neither.

## The idea: a phone book that may list several numbers

Look up a company in a phone book and you may find three numbers. You dial the first. If nobody picks up, you dial the next one. You don't conclude that the company has closed because the first line was dead.

`getaddrinfo()` is the phone book. You give it a name and a port, and it returns a **list** of ready-made addresses. A name can have an IPv6 and an IPv4 address, or several of each. Your job is to try them in order until one works.

Where the numbers come from depends on the name. `localhost` is in a file on the Pi, `/etc/hosts`. For `example.com` the function asks another machine on the network, using a system named DNS. In module 11 you write that question yourself, byte by byte. Today you only use the answer.

## How it works, exactly

You describe what you want in a struct called hints, and you get a linked list back:

```text
  "localhost", "5000", hints
        |
        |  getaddrinfo()
        v
 +-------------+         +-------------+
 | ai_family   |         | ai_family   |
 | ai_addrlen  |         | ai_addrlen  |
 | ai_next ----|-------->| ai_next     |--> nullptr
 | ai_addr     |         | ai_addr     |
 +----|--------+         +----|--------+
      v                       v
  sockaddr_in6            sockaddr_in
  ::1, 5000               127.0.0.1, 5000
```

| Field of `addrinfo` | In the hints | In the result |
|---|---|---|
| `ai_family` | `AF_UNSPEC` = both families are welcome | `AF_INET` or `AF_INET6` |
| `ai_socktype` | `SOCK_STREAM` = I want TCP | same |
| `ai_flags` | extra wishes, for example `AI_NUMERICSERV` | not used |
| `ai_addr`, `ai_addrlen` | leave empty | the finished address and its size |
| `ai_next` | leave empty | the next entry, or `nullptr` |

Set `ai_socktype`. If you leave it at 0, you get every address three times: once for TCP, once for UDP, once for raw access.

`AI_NUMERICSERV` says that the port is written as a number. Without it, the function also accepts service names such as `"http"` and looks them up in a file. When your port is a number already, the flag saves that search.

Three things are different from the system calls you know:

1. **It has its own error codes.** `getaddrinfo` is a library function, not a system call. It returns 0 or a code such as `EAI_NONAME`, and `gai_strerror(code)` turns that into text. It does not set `errno`. There is one exception: the code `EAI_SYSTEM` means "a system call failed, and *now* look at `errno`".
2. **You must free the list** with `freeaddrinfo()`. The function allocated it, and nobody else will release it.
3. **It can be slow.** If it has to ask another machine and the answer does not come, it waits for several seconds.

> **Common mistake:** Printing `strerror(errno)` after `getaddrinfo` failed. You get a leftover from some earlier call, for example "Success" or "No such file or directory", and look for the problem in the wrong place.

The opposite direction, from an address struct to text, is `getnameinfo()`. With the flag `NI_NUMERICHOST` it prints the number and asks nobody. It works for both families, so you never need to look into the structs yourself.

## See it in C++

`m07-tcp-clients/demos/lookup.cpp` prints every address and tries each one:

```cpp
// Turns a name into addresses, then tries every address in turn.
//   lookup HOST PORT           for example: lookup localhost 5000
#include <netdb.h>       // getaddrinfo(), getnameinfo(), gai_strerror()
#include <sys/socket.h>

#include <cerrno>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/unique_fd.hpp"

// The address as text, for either family.
std::string describe(const addrinfo& entry) {
  char host[NI_MAXHOST];
  const int code = ::getnameinfo(entry.ai_addr, entry.ai_addrlen, host, sizeof host,
                                 nullptr, 0, NI_NUMERICHOST);
  if (code != 0) return ::gai_strerror(code);
  return (entry.ai_family == AF_INET6 ? "IPv6  " : "IPv4  ") + std::string(host);
}

// Returns 0 if somebody answered there, otherwise the errno value.
int try_address(const addrinfo& entry) {
  const nk::UniqueFd fd(::socket(entry.ai_family, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) return errno;
  return ::connect(fd.get(), entry.ai_addr, entry.ai_addrlen) == 0 ? 0 : errno;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: lookup HOST PORT\n";
    return 2;
  }
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;      // IPv4 or IPv6, we take both
  hints.ai_socktype = SOCK_STREAM;  // we want to use TCP

  addrinfo* list = nullptr;
  const int code = ::getaddrinfo(argv[1], argv[2], &hints, &list);
  if (code != 0) {  // not errno: this function has its own error numbers
    std::cerr << argv[1] << ": " << ::gai_strerror(code) << "\n";
    return 1;
  }

  bool connected = false;
  for (const addrinfo* entry = list; entry != nullptr && !connected; entry = entry->ai_next) {
    const int error = try_address(*entry);
    connected = error == 0;
    std::cout << describe(*entry) << "  " << (connected ? "connected" : std::strerror(error)) << "\n";
  }
  ::freeaddrinfo(list);  // the list was allocated for us; we must give it back
  return connected ? 0 : 1;
}
```

The lines that matter:

- `socket(entry.ai_family, ...)`. The family comes from the entry, not from us. An IPv6 address needs an IPv6 socket.
- `connect(fd.get(), entry.ai_addr, entry.ai_addrlen)`. No cast and no byte order. The entry already contains a finished `sockaddr` and its length.
- Each attempt makes a **new** socket. After a failed `connect` the old one is not reliable any more, so we throw it away. `UniqueFd` does that on return.
- `return errno;` copies the value before `fd` is destroyed. On return the destructor of `UniqueFd` calls `close()`, and a call that succeeds may change `errno` too. So after a failed `connect`, copy `errno` into a variable of your own while the `UniqueFd` is still alive. If you want to throw it later, put it back first: `errno = saved;`, then `throw_errno(...)`. You need this in the lab.
- The loop ends at the first success.

## Run it

In terminal A, listen on IPv4 only:

```text
pi@sentinel:~ $ nc -4 -l 5000
```

In terminal B:

```text
pi@sentinel:~/course/code $ g++ -std=c++20 -Wall -Wextra -Inetkit/include \
    m07-tcp-clients/demos/lookup.cpp -o /tmp/lookup
pi@sentinel:~/course/code $ /tmp/lookup localhost 5000
```

Expected on the Pi:

```text
IPv6  ::1  Connection refused
IPv4  127.0.0.1  connected
```

There is the phone book at work. `localhost` has two addresses on the Pi, and IPv6 comes first. `nc` listens on IPv4 only, so the first call is refused and the second succeeds. A client that tried only the first address would report "Connection refused" for a service that is running.

On a machine without IPv6 you see only the second line. That is also fine: the list contains what exists.

Now a name that does not exist. The ending `.invalid` is reserved for exactly this kind of test:

```text
pi@sentinel:~/course/code $ /tmp/lookup no-such-name.invalid 5000
no-such-name.invalid: Name or service not known
```

If your Pi is online, also try `/tmp/lookup example.com 80`. Your numbers depend on where you live and on your provider. If the IPv6 line says "Network is unreachable", your home network has no IPv6. The loop moves on, as it should.

> **Pi 4B limit:** The Pi has two network interfaces, Ethernet and Wi-Fi, and either can be up or down when your program starts. A device that boots after a power cut may ask for a name before the network is ready, and get "Temporary failure in name resolution". Treat a failed lookup as "try again later", not as "this name is wrong".

## Keeping an address

The list disappears when you call `freeaddrinfo`. If you want to keep the addresses, for example to return them from a function, copy the bytes out first. `ai_addr` can point to a small IPv4 struct or a larger IPv6 one. `sockaddr_storage` has room for both, so copy into that and remember the length:

```cpp
sockaddr_storage storage{};
std::memcpy(&storage, entry->ai_addr, entry->ai_addrlen);
socklen_t length = entry->ai_addrlen;
```

Copying the pointer `ai_addr` instead would leave you with a pointer into freed memory. That is the same dangling problem that you saw with `string_view` in module 02.

To read the port back out of such a storage, check the family (`storage.ss_family`), look at the memory as the matching struct, and convert:

```cpp
const auto* in = reinterpret_cast<const sockaddr_in*>(&storage);
std::uint16_t port = ntohs(in->sin_port);   // sockaddr_in6: sin6_port
```

When you print an address with its port, write IPv6 as `[::1]:5000`, with brackets. IPv6 addresses contain colons, so without brackets nobody can tell where the address ends and the port begins.

> **On the bench:** Nothing to wire. Run `/tmp/lookup` with your laptop's address and port 5050 while `nc -l 5050` runs on the laptop. If the Pi can reach it, the tutorial will work too.

## Check yourself

1. `getaddrinfo` returns -2. What do you print?

<details><summary>Answer</summary><code>gai_strerror(-2)</code>, which says "Name or service not known". <code>errno</code> has nothing to do with it, unless the code is <code>EAI_SYSTEM</code>.</details>

2. A program tries only the first entry of the list. When does it fail although the service is running?

<details><summary>Answer</summary>When the first address does not work and a later one does. The typical case: the name has an IPv6 and an IPv4 address, and the service listens on IPv4 only.</details>

3. Why is a `sockaddr` (16 bytes) the wrong type to copy an entry into?

<details><summary>Answer</summary>An IPv6 address needs 28 bytes. You would write past the end, or cut the address off. <code>sockaddr_storage</code> is large enough for every family.</details>

## Recap

- `getaddrinfo` turns a name and a port into a list of finished addresses, for IPv4 and IPv6 alike.
- Try them in order, with a fresh socket each time. Report failure only when the list is used up.
- Its errors go through `gai_strerror`, and its list must be freed.

You can now reach any machine that has a name. So far you have only talked. Next you listen, and the first thing you hear will not look like what was said.
