# An address to keep

**Where we are.** `getaddrinfo` made a list of forms for us, and we had to give the list back (lesson 3). A function that looks up a name and *returns* the addresses has a problem: at its closing brace the list is gone. This lesson makes a copy that lasts, in a type that fits every address.

## The page and the library book

You find an address in a library book. You could note down "page 112". That is no use once the book is back on its shelf. You have to copy what stands on the page.

`ai_addr` is such a page number, a pointer into the list. After `freeaddrinfo` it points to memory that belongs to nobody. It is the same trap as the `string_view` in module 02 that outlived its text.

So we copy the bytes. But into what? An IPv4 form has 16 bytes and an IPv6 form has 28, and we find out which only when the program runs.

> **Key term — sockaddr_storage:** a struct that is large enough for the form of any family. It begins with the family, like all the others. The rest is empty room.

Room alone isn't enough. `connect` wants to know how many bytes are in use. For such lengths the socket functions have a type of their own, `socklen_t`. On the Pi it is a whole number of 32 bits, without a sign.

So an address that you keep always has two parts:

```text
 storage  [family|port|ip ......|      empty      ]
          |<---- in use ------->|
          |<------------ 128 bytes -------------->|

 length   16 for IPv4, 28 for IPv6
```

## Copy in, read out

Copying is one line, and the size comes from the list:

```cpp
std::memcpy(&address.storage, entry->ai_addr, entry->ai_addrlen);
```

To read the port again, look at the family first. Then look at the same memory as the form that belongs to it:

```cpp
if (address.storage.ss_family == AF_INET) {
  return ntohs(reinterpret_cast<const sockaddr_in*>(&address.storage)->sin_port);
}
```

In a `sockaddr_storage` the family field is called `ss_family`. The port inside is still in network order, so `ntohs` turns it round.

## See it in C++

`demos/keep_address.cpp` looks up a name, frees the list, and prints what it has kept:

```cpp
// Copies addresses out of the list, frees the list, and can still read them.
//   keep_address HOST PORT     for example: keep_address localhost 9000
#include <netdb.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <cstring>
#include <exception>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>

#include "call.hpp"   // for parse_number

struct Kept {
  sockaddr_storage storage{};   // room for an address of any family
  socklen_t length = 0;         // how much of the room is in use
};

std::uint16_t port_of(const Kept& address) {
  if (address.storage.ss_family == AF_INET) {
    return ntohs(reinterpret_cast<const sockaddr_in*>(&address.storage)->sin_port);
  }
  if (address.storage.ss_family == AF_INET6) {
    return ntohs(reinterpret_cast<const sockaddr_in6*>(&address.storage)->sin6_port);
  }
  return 0;
}

std::vector<Kept> look_up(const std::string& host, int port) {
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  hints.ai_flags = AI_NUMERICSERV;
  addrinfo* list = nullptr;
  const int code = ::getaddrinfo(host.c_str(), std::to_string(port).c_str(), &hints, &list);
  if (code != 0) throw std::runtime_error(host + ": " + ::gai_strerror(code));
  std::vector<Kept> result;
  for (const addrinfo* entry = list; entry != nullptr; entry = entry->ai_next) {
    Kept address;
    std::memcpy(&address.storage, entry->ai_addr, entry->ai_addrlen);   // the bytes, not the pointer
    address.length = entry->ai_addrlen;
    result.push_back(address);
  }
  ::freeaddrinfo(list);
  return result;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: keep_address HOST PORT\n";
    return 2;
  }
  std::cout << "sockaddr " << sizeof(sockaddr) << " bytes, sockaddr_in " << sizeof(sockaddr_in)
            << ", sockaddr_in6 " << sizeof(sockaddr_in6) << ", sockaddr_storage "
            << sizeof(sockaddr_storage) << "\n";
  try {
    const int port = parse_number(argv[2], 1, 65535);   // getaddrinfo would not notice 70000
    for (const Kept& address : look_up(argv[1], port)) {
      std::cout << "family " << address.storage.ss_family << ", " << address.length
                << " bytes, port " << port_of(address) << "\n";
    }
  } catch (const std::exception& problem) {
    std::cerr << "keep_address: " << problem.what() << "\n";
    return 1;
  }
}
```

- `Kept` is a storage and a length, always together. In the lab this pair gets the name `SocketAddress`, and learns to print itself.
- The copy happens **before** `freeaddrinfo`. Afterwards nobody needs the list.
- `port_of` asks for the family, and has an answer for a family that it doesn't know. An empty `Kept` has the family 0, and so its port is 0.
- `parse_number` from lesson 1 checks the port **before** the lookup. `AI_NUMERICSERV` only says "this is a number". It doesn't say that the number fits. Without our check, `keep_address localhost 70000` printed port 4464 and no error: 70000 needs 17 bits, and the form keeps 16 of them.
- If the lookup fails, `look_up` throws. `main` prints the reason and returns 1, so a script can see the failure, too.
- `look_up` returns a `std::vector` by value. That works, because a `Kept` has no pointers in it. It can be copied and moved like a number.

There is one weak place. If `push_back` throws because the memory is full, `freeaddrinfo` is never reached. Module 02 taught the cure: a guard. In the lab a `unique_ptr` does that job, and that line is given to you.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m07/keep_address localhost 9000
sockaddr 16 bytes, sockaddr_in 16, sockaddr_in6 28, sockaddr_storage 128
family 10, 28 bytes, port 9000
family 2, 16 bytes, port 9000
```

2 is `AF_INET`, and 10 is `AF_INET6`. Look at the first line, too. `sockaddr`, the general type in the call of `connect`, has only 16 bytes. An IPv6 address does not fit into it.

> **Common mistake:** Copying `sizeof(sockaddr)` bytes, because the pointer has the type `sockaddr*`. With IPv4 that is right by luck. An IPv6 address loses its last bytes. In our test, `2001:db8::7` turned into `2001:db8::`. That is a valid address of another machine, and no error tells you.

## Writing it down for people

`getnameinfo` from lesson 3 takes a pointer and a length, so it also works with what you have kept:

```cpp
::getnameinfo(reinterpret_cast<const sockaddr*>(&address.storage), address.length,
              host, sizeof host, nullptr, 0, NI_NUMERICHOST)
```

With the port behind it, an IPv4 address reads `192.168.1.23:9000`. For IPv6 there is a snag, because the address itself is full of colons. Where does the port begin in `2001:db8::7:443`? So IPv6 goes into square brackets: `[2001:db8::7]:443`. You have seen this form in the address line of a browser, perhaps without wondering why.

> **Pi 4B limit:** 128 bytes for an address of 16 look wasteful. A list of ten addresses takes a little over 1 KB, and your Pi has at least a million of those. Here a simple type is worth more than the memory. In a packet that goes out over the radio we would decide differently.

> **On the bench:** Run `keep_address example.com 443`. How many addresses of which family does your Pi get, and which size does each one have?

## Check yourself

1. A function returns `list->ai_addr`, after it has called `freeaddrinfo(list)`. What does the caller get?

<details><summary>Answer</summary>A pointer to memory that has been given back. It may still look right for a while, and then change. Valgrind reports it as an invalid read.</details>

2. You have kept 28 bytes of an address, but forgotten to set the length. What goes wrong?

<details><summary>Answer</summary>The length is 0, so <code>connect</code> and <code>getnameinfo</code> are told that there is no address at all. Both refuse it.</details>

3. Why does `port_of` look at the family before it reads the port?

<details><summary>Answer</summary>The family says which form lies in the storage. For IPv4 and IPv6 the port happens to stand at the same place, but other families have no port at all. Then the bytes there mean something else.</details>

## Recap

- A pointer into the list dies with the list. Copy the bytes, `ai_addrlen` of them.
- `sockaddr_storage` has room for every family. Keep the length beside it.
- Read the family first, and then the matching form. IPv6 is written in brackets.

You have several addresses in your hand now. Which one do you call?
