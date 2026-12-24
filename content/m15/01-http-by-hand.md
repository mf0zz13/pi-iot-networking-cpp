# An HTTP request, typed by hand

**Where we are.** In module 14 you finished an event loop that serves many sockets, keeps time and stops cleanly. In modules 08 and 09 you put your own languages on such sockets: a line of text for an LED, then SNP frames. They work, but only your own programs speak them. Your phone does not. This module gives the Pi a language that every phone, browser and script already knows.

## Type one yourself

Before any theory, hold a conversation. Build the demos of this module and start the first one:

```text
pi@sentinel:~/course/code $ cmake -S m15-http-json -B build/m15
pi@sentinel:~/course/code $ cmake --build build/m15 -j2
pi@sentinel:~/course/code $ ./build/m15/one_page
one_page is waiting on port 8080
```

Open a second SSH window. You know `nc` from module 06. The new option `-C` makes the Enter key send two bytes, `\r\n`, instead of `\n` alone. You will see in a moment why that matters.

```text
pi@sentinel:~ $ nc -C 127.0.0.1 8080
```

Nothing happens, because the server waits for you. Type these two lines, then press Enter once more on an empty line:

```text
GET / HTTP/1.1
Host: sentinel
```

The answer comes the moment you finish the empty line:

```text
HTTP/1.1 200 OK
Content-Type: text/plain
Content-Length: 18

Hello from the Pi
```

You have done what a browser does for every page. The connection is still open. Type another request with `GET /again HTTP/1.1`, and you get a second answer. Ctrl-C ends `nc`.

> **Key term — HTTP:** the language of the web. A client sends a **request**, a server sends back one **response**, and both are mostly readable text over TCP. This course uses version 1.1. Newer versions carry the same information in binary form.

## A form with an attachment

Think of a paper form sent by post. The top line says what you want. Below it are labelled boxes. Then there is a gap, and behind it perhaps an attachment. Requests and responses share this layout:

```text
 request                       response
+---------------------------+ +---------------------------+
| PUT /leds/red HTTP/1.1    | | HTTP/1.1 200 OK           |
+---------------------------+ +---------------------------+
| Host: sentinel            | | Content-Type: text/plain  |
| Content-Length: 2         | | Content-Length: 5         |
+---------------------------+ +---------------------------+
| (empty line)              | | (empty line)              |
+---------------------------+ +---------------------------+
| on                        | | done\n                    |
+---------------------------+ +---------------------------+
   start line, headers, empty line, body
```

- The **start line** of a request has three words: the **method** (what to do), the **target** (to what), and the version. In a response it is the version, a **status code** and a phrase for humans.
- **Headers** are lines of the form `Name: value`. In names, upper and lower case do not matter: `content-length` and `Content-Length` are the same header.
- The **empty line** ends the headers. It is never optional.
- The **body** is the attachment: a page, a picture, a command. Many messages have none.

Every line ends with `\r\n`, two bytes. The habit comes from the days of teleprinters, where moving the paper up and moving the carriage back were two commands. The header `Host` is required in version 1.1. One server may hold many sites, and this header says which one you want.

## Methods and status codes

| Method | Asks the server to | Body in the request | Safe to repeat? |
|---|---|---|---|
| `GET` | show something, and change nothing | no | yes |
| `HEAD` | answer like `GET`, but without the body | no | yes |
| `PUT` | store this as the new state | yes | yes |
| `POST` | process this | usually | no, it may act twice |
| `DELETE` | remove something | no | yes |

The last column matters on a bad network. In module 10 you learned that a lost answer looks exactly like a lost request, and that a request is **idempotent** if carrying it out twice has the same effect as once. HTTP builds that idea into its methods. A client may repeat a `PUT` when it is not sure that the first one arrived. "Red is on" can be put twice. "Toggle red" cannot, and belongs to `POST` at best.

The status code is for the program, and the phrase behind it is for you. The first digit tells most of the story:

| Code | Meaning | Examples |
|---|---|---|
| 2xx | it worked | 200 OK, 204 No Content |
| 3xx | look somewhere else | 303 See Other, 304 Not Modified |
| 4xx | your request is wrong | 400 Bad Request, 404 Not Found, 405 Method Not Allowed |
| 5xx | the server has a problem | 500 Internal Server Error, 503 Service Unavailable |

The line between 4xx and 5xx is worth respecting. After a 4xx, sending the same request again is pointless. After a 503, trying again later makes sense, with the backoff from module 14.

> **Coming from C#:** `HttpClient` and ASP.NET hide all of this behind objects. The bytes underneath are the ones you typed. Here you will write the layer that those classes contain.

## See it in C++

This is `demos/one_page.cpp`, the server you talked to. It knows one answer and serves one visitor at a time, like the servers of module 08:

```cpp
// A web server that knows one answer. It shows every request exactly as it arrived.
//   one_page [bind-address]          always port 8080, default 127.0.0.1
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;

// Makes the invisible line endings visible.
void show(const std::string& text) {
  for (const char c : text) {
    if (c == '\r') std::cout << "\\r";
    else if (c == '\n') std::cout << "\\n\n";
    else std::cout << c;
  }
  std::cout << "---- " << text.size() << " bytes" << std::endl;
}

void serve(int fd) {
  nk::set_io_timeout(fd, 60s);   // time enough to type by hand
  std::string received;
  std::array<std::uint8_t, 1024> buffer;
  while (true) {
    const std::size_t count = nk::recv_some(fd, buffer);
    if (count == 0) return;
    received += nk::to_text(nk::ByteView(buffer).first(count));

    // An empty line ends the request: the end of one line, directly followed by another end.
    const std::size_t end = received.find("\r\n\r\n");
    if (end == std::string::npos) continue;
    const std::string request = received.substr(0, end + 4);
    received.erase(0, end + 4);
    show(request);

    const std::string body = "Hello from the Pi\n";
    nk::send_all(fd, nk::as_bytes("HTTP/1.1 200 OK\r\n"
                                  "Content-Type: text/plain\r\n"
                                  "Content-Length: " + std::to_string(body.size()) + "\r\n"
                                  "\r\n" + body));
    if (request.find("\r\nConnection: close\r\n") != std::string::npos) return;
  }
}

int main(int argc, char** argv) {
  try {
    const nk::UniqueFd listener = nk::tcp_listen(8080, argc > 1 ? argv[1] : "127.0.0.1");
    std::cout << "one_page is waiting on port 8080" << std::endl;
    while (true) {
      const nk::Accepted visitor = nk::tcp_accept(listener.get());
      try {
        serve(visitor.fd.get());
      } catch (const std::system_error& problem) {
        std::cout << "visitor dropped: " << problem.what() << std::endl;
      }
    }
  } catch (const std::exception& problem) {
    std::cerr << "one_page: " << problem.what() << "\n";
    return 1;
  }
}
```

- `received.find("\r\n\r\n")` looks for the empty line: a line end directly after another line end. Until it is there, the loop goes back for more bytes. Your typing arrived line by line.
- The answer is one string. `Content-Length` counts the bytes of the body, and only of the body.
- The check for `Connection: close` lets the client say that it wants no second answer. Lesson 2 is about that.
- The server never looks at the method or the target. It would answer `DELETE /everything` with a friendly hello.

## Run it

The first window shows your request, with its line ends made visible:

```text
GET / HTTP/1.1\r\n
Host: sentinel\r\n
\r\n
---- 34 bytes
```

Now let a real client do the typing. **curl** is a command-line client for HTTP. `-v` shows both sides of the conversation, `>` for sent and `<` for received. Here are those lines; curl prints a few more that start with `*`, and your version number may differ:

```text
$ curl -v http://127.0.0.1:8080/
> GET / HTTP/1.1
> Host: 127.0.0.1:8080
> User-Agent: curl/8.5.0
> Accept: */*
>
< HTTP/1.1 200 OK
< Content-Type: text/plain
< Content-Length: 18
<
Hello from the Pi
```

It is your request with two more headers. You will use three more options in this module: `-i` shows the response headers, `-X` chooses the method, and `-d` sends a body.

You can also stand on the other side. Let `nc` play the server and look at what curl sends. The option `-m 2` makes curl give up after two seconds, because `nc` will not answer:

```text
$ nc -l 127.0.0.1 9000 > got.txt &
$ curl -m 2 -X PUT -d on http://127.0.0.1:9000/leds/red
$ cat got.txt
PUT /leds/red HTTP/1.1
Host: 127.0.0.1:9000
User-Agent: curl/8.5.0
Accept: */*
Content-Length: 2
Content-Type: application/x-www-form-urlencoded

on
```

The body `on` sits behind the empty line, and `Content-Length` announces its two bytes. The `Content-Type` is curl's guess. Our servers will ignore it.

> **Common mistake:** Using `nc` without `-C`, or writing `"\n"` in your own code. The line then ends with one byte, the server never finds `\r\n\r\n`, and both sides wait for each other. If a request hangs, check the line ends first.

> **Pi 4B limit:** Most web servers put a `Date` header into every answer. The Pi has no battery-backed clock, so after a power cut its date is wrong until the network has set it. A server without a reliable clock should leave the header out, and all our servers do. No date is better than a false one.

> **On the bench:** Start `one_page 0.0.0.0` and open `http://sentinel.local:8080/` in your phone's browser, on the same Wi-Fi. Look at the first window: count the headers your phone sends without telling you. You may also see a request for `/favicon.ico`. The browser wants an icon for its tab and asks by itself.

## Check yourself

1. You type `GET / HTTP/1.1` and press Enter once. Nothing comes back. Is the server broken?

<details><summary>Answer</summary>No. The empty line is missing, so the request is not finished. More headers could still follow.</details>

2. A client asks for `/leds/blue`, but there is no blue LED. Which kind of status code fits, 4xx or 5xx?

<details><summary>Answer</summary>4xx, here 404 Not Found. The server is fine. The request asks for something that does not exist, and repeating it will not help.</details>

3. Why is "toggle the LED" a poor command for a network?

<details><summary>Answer</summary>It is not idempotent. If the answer is lost, the client cannot know whether to repeat it. "Set to on" may be repeated without harm.</details>

## Recap

- An HTTP message is a start line, headers, an empty line and perhaps a body. Lines end with `\r\n`.
- The method says what to do, the target says to what, and the status code says how it went.
- With `nc` and `curl -v` you can always look at the real bytes.

You stopped reading at the empty line. That works only as long as nobody sends a body, and it says nothing about when an answer is over. The next lesson finds the end of a message.
