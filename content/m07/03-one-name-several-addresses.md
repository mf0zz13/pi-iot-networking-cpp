# One name, several addresses

**Where we are.** You can fill in the form for one IPv4 address (lesson 2). But the person who sets up your device types a name, such as `example.com`. And behind a name there may be an IPv6 address, for which our form has no room. This lesson looks the name up, and the answer is a surprise: it is a list.

## The phone book

Look up a company in a phone book. You find a number for the office, one for the warehouse, and one for the evenings. The book doesn't know which of them will answer today. It gives you all of them.

`getaddrinfo()` is this phone book. You give it a name and a port, and it gives you a list of forms, filled in and ready for `connect`, for IPv4 and IPv6 alike.

Where the answers come from depends on the name. `localhost` is in a file on your Pi, `/etc/hosts`. For `example.com` the function asks another machine on the network, over a system called DNS. In module 11 you write that question yourself, byte by byte. Today we use the answer.

## How it works, exactly

You say what you want in a struct called hints. You get a **linked list** back: each entry has a pointer to the next one, and the last one has `nullptr`.

```text
 "localhost", "9000", hints
       |
       |  getaddrinfo()
       v
 +-------------+         +-------------+
 | ai_family   |         | ai_family   |
 | ai_addrlen  |         | ai_addrlen  |
 | ai_addr  ---|--+      | ai_addr  ---|--+
 | ai_next  ---|------>  | ai_next     |  |
 +-------------+  |      +--= nullptr--+  |
                  v                       v
           sockaddr_in6              sockaddr_in
           ::1, 9000                 127.0.0.1, 9000
```

| Field | In your hints | In the answer |
|---|---|---|
| `ai_family` | `AF_UNSPEC`: both are welcome | `AF_INET` or `AF_INET6` |
| `ai_socktype` | `SOCK_STREAM`: I want TCP | the same |
| `ai_flags` | wishes, such as `AI_NUMERICSERV` | – |
| `ai_addr`, `ai_addrlen` | – | the form, and its size |
| `ai_next` | – | the next entry, or `nullptr` |

Don't forget `ai_socktype`. If it is 0, you get every address once for each kind of socket. The tool `getent` shows what that looks like:

```text
$ getent ahosts localhost
::1             STREAM localhost
::1             DGRAM  
::1             RAW    
127.0.0.1       STREAM 
127.0.0.1       DGRAM  
127.0.0.1       RAW    
```

Two addresses, and six lines.

`AI_NUMERICSERV` says that the port is a number. Without it, the function would also take names such as `"https"`, and look them up in one more file.

## Not a system call

`getaddrinfo` is a function of the C library, and it has three habits that you don't know yet:

1. **It has error numbers of its own.** It returns 0 or a code, and `gai_strerror(code)` turns that into text. `errno` has nothing to do with it. There is one exception. The code `EAI_SYSTEM` means "a system call has failed", and then the reason *is* in `errno`.
2. **You give the list back,** with `freeaddrinfo()`. The function has made it for you, and nobody else will free it.
3. **It can take its time.** If the machine it asks doesn't answer, it waits for several seconds.

The way back, from a form to a text, is `getnameinfo()`. With the flag `NI_NUMERICHOST` it writes down the number and asks nobody. It knows both families, so you don't have to look into the form.

## See it in C++

`demos/phone_book.cpp`:

```cpp
// Looks up a name, and prints every address that belongs to it.
//   phone_book HOST            for example: phone_book localhost
#include <netdb.h>       // getaddrinfo(), getnameinfo(), gai_strerror()
#include <sys/socket.h>

#include <iostream>
#include <string>

// The address as text, for either family.
std::string describe(const addrinfo& entry) {
  char host[NI_MAXHOST];
  const int code = ::getnameinfo(entry.ai_addr, entry.ai_addrlen, host, sizeof host,
                                 nullptr, 0, NI_NUMERICHOST);
  if (code != 0) return ::gai_strerror(code);
  return (entry.ai_family == AF_INET6 ? "IPv6  " : "IPv4  ") + std::string(host);
}

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: phone_book HOST\n";
    return 2;
  }
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;      // IPv4 or IPv6, both are welcome
  hints.ai_socktype = SOCK_STREAM;  // we want to use TCP
  hints.ai_flags = AI_NUMERICSERV;  // the port below is a number, not a name

  addrinfo* list = nullptr;
  const int code = ::getaddrinfo(argv[1], "9000", &hints, &list);
  if (code != 0) {   // not errno: this function has error numbers of its own
    std::cerr << argv[1] << ": " << ::gai_strerror(code) << "\n";
    return 1;
  }
  for (const addrinfo* entry = list; entry != nullptr; entry = entry->ai_next) {
    std::cout << describe(*entry) << "\n";
  }
  ::freeaddrinfo(list);   // the list was made for us, and nobody else gives it back
}
```

- `addrinfo hints{};` sets all fields to zero first. The function insists on that for the fields that you don't use.
- But for `ai_socktype` a zero is a wish of its own: "every kind of socket". So if you forget that line, nothing fails. The list only gets longer, as with `getent`.
- `&list` is the address of a pointer. The function puts the start of its list there.
- `if (code != 0)` comes before everything else. After a failure there is no list to walk, and none to free.
- The `for` loop is the usual way through a linked list: begin at the start, go on to `ai_next`, stop at `nullptr`.
- `NI_MAXHOST` is a size that is enough for any answer.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m07/phone_book localhost
IPv6  ::1
IPv4  127.0.0.1
pi@sentinel:~/course/code $ ./build/m07/phone_book example.com
IPv6  2606:4700:10::6814:179a
IPv6  2606:4700:10::ac42:93f3
IPv4  172.66.147.243
IPv4  104.20.23.154
```

You see other numbers for `example.com`. They change with time and place. An IPv6 address has 128 bits, is written in hex, and `::` stands for a row of zeros. You don't need to know more about it, because the library handles it for you.

A number works as well as a name. Nobody is asked then:

```text
pi@sentinel:~/course/code $ ./build/m07/phone_book 192.168.1.23
IPv4  192.168.1.23
```

But `getaddrinfo` reads numbers as generously as `ping` did in module 06, lesson 5. Compare it with your own strict reader, which sits in `hello_tcp`:

```text
pi@sentinel:~/course/code $ ./build/m07/phone_book 010.0.0.1
IPv4  8.0.0.1
pi@sentinel:~/course/code $ ./build/m07/hello_tcp 010.0.0.1 9000
hello_tcp: "010.0.0.1" is not an IPv4 address
```

| You expect | Use | `010.0.0.1` |
|---|---|---|
| an IPv4 address, and nothing else | `Ipv4Addr::parse` | refused |
| a host: a name or any address | `getaddrinfo` | 8.0.0.1, a stranger |

So `getaddrinfo` looks something up. It doesn't check for you whether somebody has typed an address properly.

And a name that doesn't exist. The ending `.invalid` is reserved for such tests:

```text
pi@sentinel:~/course/code $ ./build/m07/phone_book no-such-name.invalid
no-such-name.invalid: Name or service not known
```

> **Common mistake:** Printing `strerror(errno)` when `getaddrinfo` has failed. You get what some earlier call has left there. In one of our tests that was "Message too long". Imagine searching for *that* in the log of a device whose user has mistyped a name.

> **Pi 4B limit:** After a power cut your Pi may be ready before the router in the hallway is. A lookup in that minute fails with "Temporary failure in name resolution". So a failed lookup means "try again later", and not "this name is wrong". Your finished device keeps trying.

> **On the bench:** Look up `sentinel.local`, the name that you log in with, on the Pi itself. Then look up the name of your router's settings page, if it has one. Which of them have an IPv6 address too?

## Check yourself

1. `getaddrinfo` returns -2. What do you print?

<details><summary>Answer</summary><code>gai_strerror(-2)</code>, and that says "Name or service not known". <code>errno</code> counts only if the code is <code>EAI_SYSTEM</code>.</details>

2. A colleague's program prints every address three times. What did they forget?

<details><summary>Answer</summary>To set <code>ai_socktype</code> in the hints. Then each address comes once for TCP, once for UDP, and once for direct access to IP packets.</details>

3. Why does `phone_book` not call `freeaddrinfo` when the lookup fails?

<details><summary>Answer</summary>There is no list. <code>list</code> is still <code>nullptr</code>, because the function has nothing to put there.</details>

## Recap

- A name leads to a list of addresses, IPv6 and IPv4 mixed.
- `getaddrinfo` fills in the forms for you, byte order included. Set `ai_socktype`, or each address comes once for every kind of socket.
- Its errors go through `gai_strerror`, and its list goes back with `freeaddrinfo`.

The list has to be given back. But you want to use the addresses afterwards. So you have to copy them, and there is one obvious way to do that wrong.
