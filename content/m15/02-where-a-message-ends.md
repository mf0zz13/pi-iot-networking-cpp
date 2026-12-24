# URLs, and where a message ends

**Where we are.** In lesson 1 you were the client, and you saw with your own eyes when the answer was complete. A program has no eyes. It has a TCP stream, which since module 07 you know as bytes without boundaries. In this lesson you write the client: first it must find out whom to call, then when to stop reading.

## From a URL to a connection

A **URL** is an address with everything a client needs, written in one line. Each part goes to a different place:

```text
http://sentinel.local:8080/api/status?unit=c#top
\__/   \____________/ \__/\________________/ \_/
scheme     host       port   path and query  fragment
```

| Part | What the client does with it |
|---|---|
| scheme | chooses the protocol: `http` is plain, `https` is encrypted (module 16) |
| host | looks it up, connects to it, and repeats it in the `Host` header |
| port | connects to it. If it is missing: 80 for `http`, 443 for `https` |
| path and query | becomes the target in the request line. If it is missing: `/` |
| fragment | keeps it. It is a note for the browser and is never sent |

Cut from left to right and each cut is easy. Up to `://` it is the scheme. Then up to the first `/` or `?` it is host and port. The rest is the target, and if it does not begin with `/`, one is put in front. One trap: `http://good.example@evil.example/` goes to `evil.example`, because everything before an `@` is a user name. The library in the lab refuses such URLs.

## Three ways to say "that was all"

In module 09 every SNP frame began with its length. HTTP is older and less tidy. There are three ways to mark the end of a body, and a client must know them all.

**1. A `Content-Length` header.** The number of bytes in the body is known and is sent first. This is the normal case, and the only one our own servers use.

**2. The connection closes.** No length is given, and the body goes on until the server hangs up. Old servers do this. The weakness: a cable pulled out halfway can look the same as a proper end.

**3. Chunks.** The server starts sending before it knows the total, for example while it is still computing. It sends pieces, each with its own size in hexadecimal:

```text
HTTP/1.1 200 OK\r\n
Transfer-Encoding: chunked\r\n
\r\n
5\r\n
hello\r\n
a\r\n
, world 12\r\n        <- a (hex) = 10 bytes
0\r\n                 <- size 0: that was the last
\r\n
```

You will meet chunks whenever you fetch something from a large site. Decoding them is part of the lab's library, and that part is given.

A message with neither header is treated differently in each direction:

| You are reading | Neither `Content-Length` nor chunks means |
|---|---|
| a request | no body: it is over at the empty line |
| a response | the body goes on until the connection closes |

Some responses never have a body, whatever their headers say: all codes from 100 to 199, then 204 and 304, and every answer to a `HEAD` request. The 1xx codes are interim messages such as `100 Continue`. They mean "still working on it", and the real answer follows on the same connection.

## Reading is one rule, writing is another

The table is for the reader, who has to cope with what others leave out. The writer should leave nothing to guess. So `serialize` in the lab writes a `Content-Length` into every request and into every response that may have a body, even when the body is empty:

```text
GET /api/status HTTP/1.1\r\n
Host: sentinel\r\n
Content-Length: 0\r\n
\r\n
```

In a response, that `0` is essential. An empty `200 OK` without it would tell the client to wait until the connection closes. In a `GET` request it is not needed, and curl leaves it out. Our library writes it anyway: one rule without exceptions, and the reader comes to the same result, a body of 0 bytes. Only the responses that never have a body get no `Content-Length` from us.

## Why not hang up after every answer?

Setting up a TCP connection costs one full round trip before the first useful byte. A page with ten pictures would pay that eleven times. So in HTTP/1.1 the connection stays open by default, and the client sends its next request on it.

> **Key term — keep-alive (HTTP):** using one connection for several requests, one after the other. Do not confuse it with TCP keepalive from module 14, which sends probes to find out whether the peer still exists.

Whoever does not want that says `Connection: close`. The server then closes after its answer. Two consequences follow:

- A client that keeps the connection open **must** count bytes. Nobody will hang up to tell it that the answer is over.
- A server may find two requests in one packet, or half of one. You know this problem from SNP, and lesson 3 solves it.

> **Common mistake:** Reading until the server closes, without asking it to close. In a test against your own simple server it works. Against a real one, the program hangs until a timeout.

## See it in C++

`demos/fetch.cpp` shows all three attitudes: ask for a close, hope for a close, or count.

```cpp
// Fetches a page, with three ideas of where the answer ends.
//   fetch URL close     ask the server to close, and read until it does
//   fetch URL wait      do not ask, and still read until it closes
//   fetch URL length    count the body, and use the same connection twice
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

#include "nk/bytes.hpp"
#include "nk/connect.hpp"
#include "nk/tcp.hpp"

using namespace std::chrono_literals;

struct Place {
  std::string host;
  std::uint16_t port = 80;
  std::string path = "/";
};

// http://host:port/path, cut from left to right.
Place split_url(std::string url) {
  const std::string scheme = "http://";
  if (!url.starts_with(scheme)) throw std::invalid_argument("the URL must start with http://");
  url.erase(0, scheme.size());

  Place place;
  const std::size_t slash = url.find('/');
  if (slash != std::string::npos) {
    place.path = url.substr(slash);
    url.erase(slash);
  }
  const std::size_t colon = url.find(':');
  if (colon != std::string::npos) {
    const char* const end = url.data() + url.size();
    const auto result = std::from_chars(url.data() + colon + 1, end, place.port);
    if (result.ec != std::errc{} || result.ptr != end) throw std::invalid_argument("bad port");
    url.erase(colon);
  }
  if (url.empty()) throw std::invalid_argument("the URL has no host");
  place.host = url;
  return place;
}

// Adds what arrives next to `text`. False: the server closed the connection.
bool receive_more(int fd, std::string& text) {
  std::array<std::uint8_t, 1024> buffer;
  const std::size_t count = nk::recv_some(fd, buffer);
  text += nk::to_text(nk::ByteView(buffer).first(count));
  return count > 0;
}

// Reads one answer and leaves the connection open. Crude: it expects the header in exactly this
// spelling, and std::stoul is too trusting. Lesson 4 looks at that.
std::string receive_counted(int fd) {
  std::string text;
  std::size_t head = 0;
  while ((head = text.find("\r\n\r\n")) == std::string::npos) {
    if (!receive_more(fd, text)) throw std::runtime_error("closed inside the headers");
  }
  const std::string name = "\r\nContent-Length: ";
  const std::size_t at = text.find(name);
  if (at == std::string::npos || at > head) throw std::runtime_error("no Content-Length");
  const std::size_t whole = head + 4 + std::stoul(text.substr(at + name.size()));
  while (text.size() < whole) {
    if (!receive_more(fd, text)) throw std::runtime_error("closed inside the body");
  }
  return text;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: fetch URL close|wait|length\n";
    return 2;
  }
  const std::string mode = argv[2];
  const auto start = std::chrono::steady_clock::now();
  const auto elapsed = [&start] {
    const auto time = std::chrono::steady_clock::now() - start;
    return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(time).count()) + " ms";
  };
  try {
    const Place place = split_url(argv[1]);
    std::cout << "host " << place.host << ", port " << place.port << ", path " << place.path << "\n";
    const nk::UniqueFd fd = nk::tcp_connect_timeout(place.host, place.port, 3s);
    nk::set_io_timeout(fd.get(), 3s);

    std::string request = "GET " + place.path + " HTTP/1.1\r\nHost: " + place.host + "\r\n";
    if (mode == "close") request += "Connection: close\r\n";
    request += "\r\n";

    if (mode == "length") {
      for (int round = 1; round <= 2; ++round) {
        nk::send_all(fd.get(), nk::as_bytes(request));
        const std::string answer = receive_counted(fd.get());
        std::cout << "answer " << round << ": " << answer.size() << " bytes after " << elapsed() << "\n";
      }
      return 0;
    }

    nk::send_all(fd.get(), nk::as_bytes(request));
    std::string answer;
    try {
      while (receive_more(fd.get(), answer)) {}
      std::cout << answer << "[server closed after " << elapsed() << "]\n";
    } catch (const std::system_error& problem) {
      std::cout << answer << "[gave up after " << elapsed() << ": " << problem.what() << "]\n";
    }
  } catch (const std::exception& problem) {
    std::cerr << "fetch: " << problem.what() << "\n";
    return 1;
  }
}
```

The parts that matter:

- `split_url` makes the cuts from the table, but only at a `/`. `Url::parse` in the lab also handles a `?` directly behind the host. `std::from_chars` checks that the port is a number to its last character, and a `std::uint16_t` cannot hold more than 65535, so a larger port is refused as well.
- The `Host` header repeats the host from the URL. By the time the request arrives, the server has seen only an IP address.
- `receive_counted` does its job in two stages. First it reads until the empty line. Only then can it look up the length. Then it reads until `head + 4 + length` bytes are there. The `4` is the `\r\n\r\n` itself.
- The timeouts from modules 07 and 14 protect the program from a server that says nothing.

## Run it

With `one_page` from lesson 1 running in the first window:

```text
$ ./build/m15/fetch http://127.0.0.1:8080/hello close
host 127.0.0.1, port 8080, path /hello
HTTP/1.1 200 OK
Content-Type: text/plain
Content-Length: 18

Hello from the Pi
[server closed after 12 ms]
```

The same, but without asking for the close:

```text
$ ./build/m15/fetch http://127.0.0.1:8080/hello wait
host 127.0.0.1, port 8080, path /hello
HTTP/1.1 200 OK
Content-Type: text/plain
Content-Length: 18

Hello from the Pi
[gave up after 3022 ms: recv: Resource temporarily unavailable]
```

The complete answer had been there for three seconds. The program was waiting for a sign that was never going to come. The header with the `18` told it everything, and it did not listen. Now count:

```text
$ ./build/m15/fetch http://127.0.0.1:8080/hello length
host 127.0.0.1, port 8080, path /hello
answer 1: 83 bytes after 2 ms
answer 2: 83 bytes after 2 ms
```

Two answers, one connection, and no waiting. Your milliseconds will differ.

Try a real site as well, `http://example.com/` with `close`. Its headers and its page may change at any time, so no output is printed here. Look for `Content-Length` or `Transfer-Encoding: chunked` in what comes back, and decide which of the three ways this server uses.

> **Pi 4B limit:** Every open connection costs memory on the Pi, and one of the 1024 descriptors that a process may normally have. A server that allows keep-alive therefore needs two rules: a limit on visitors, and a limit on silence. The tutorial builds both.

> **On the bench:** Start `one_page 0.0.0.0` on the Pi. On your laptop, run `curl -v http://sentinel.local:8080/a http://sentinel.local:8080/b`. curl fetches both on one connection. Look for its line that says it is re-using the connection.

## Check yourself

1. A response has `Content-Length: 100`. After 60 body bytes, `recv` returns 0. What do you have?

<details><summary>Answer</summary>A broken answer. The server promised 100 bytes and hung up. Report an error, and do not treat the 60 bytes as the page. Without the length you could not have noticed.</details>

2. The URL is `http://sentinel.local?unit=c`. Which port do you connect to, and what is the target?

<details><summary>Answer</summary>Port 80, because the scheme is <code>http</code> and no port is given. The path is empty, so the target is <code>/?unit=c</code>.</details>

3. A `GET` request arrives with no `Content-Length`. Must the server wait for the client to close before it answers?

<details><summary>Answer</summary>No. A request without a length has no body. It is complete at the empty line.</details>

## Recap

- A URL is cut from left to right: scheme, host, port, target. The host also goes into the `Host` header.
- A body ends by count, by chunks, or when the connection closes. We always write the count, even if it is 0.
- HTTP/1.1 connections stay open. Read by length, not until the end of the stream.

`fetch` searches the whole text again after every piece, and it trusts one exact spelling. That is fine for a demo. A server with 32 visitors needs a parser that takes what has arrived, remembers where it was, and carries on later.
