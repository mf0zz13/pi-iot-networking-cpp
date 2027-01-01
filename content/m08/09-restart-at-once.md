# Restart at once

**Where we are.** In lesson 8 a note in the kernel blocked your port for a minute. The note is useful, so we don't want to get rid of it. We want to tell `bind` that *we* are the owners who come back. That is one line. This lesson shows what it allows, what it still forbids, and when it comes too late.

## The key with the caretaker

You have locked up your office and gone to lunch. The caretaker keeps the room number in the book, and gives it to nobody. That is right, as far as strangers are concerned. But you want to come back! So on the first day you tell the caretaker: "If the room looks empty and only my old mail lies there, I may go in again."

You didn't say: "I may also go in if somebody else is sitting there."

> **Key term — SO_REUSEADDR:** a socket option. With it, `bind` ignores the notes in TIME_WAIT that a server with the same option has left. An address and port at which somebody is **listening** are still refused.

| At this address and port there is | `bind` without it | `bind` with it |
|---|---|---|
| nothing | works | works |
| only notes of a server without it | refused | refused |
| only notes of a server with it | refused | **works** |
| a server that is listening | refused | refused |

The last line is important. If an old copy of your program is still running in some forgotten window, you want to be told.

## One line, in the right place

`setsockopt` you know from the time limits in module 07:

```cpp
const int on = 1;
if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) != 0) {
  nk::throw_errno("SO_REUSEADDR");
}
```

It has to stand **before** `bind`, because `bind` is the call that looks at the notes. Behind it, the line comes too late: `bind` has given its answer already.

And now the catch, in the two middle rows of the table. The permission also depends on whom the old mail belongs to. The **old** server must have set the option as well. Let us not believe that but try it.

## See it in C++

`demos/restart.cpp` plays "hang up, stop, start again" four times: with the option in neither server, in one of them, and in both:

```cpp
// A server hangs up on its visitor and stops. Can the next one have the port at once?
// Tries it with SO_REUSEADDR in neither server, in one of them, and in both.
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cerrno>
#include <cstdint>
#include <cstring>
#include <exception>
#include <iostream>
#include <string>

#include "nk/address.hpp"
#include "nk/tcp.hpp"

struct Attempt {
  nk::UniqueFd door;
  int error = 0;   // 0, or the errno value of the bind that failed
};

Attempt start_server(std::uint16_t port, bool reuse) {
  sockaddr_in mine{};
  mine.sin_family = AF_INET;
  mine.sin_port = htons(port);
  mine.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  const int on = reuse ? 1 : 0;
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) != 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  Attempt attempt;
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0) {
    attempt.error = errno;
    return attempt;
  }
  if (::listen(fd.get(), 64) != 0) nk::throw_errno("listen");
  attempt.door = std::move(fd);
  return attempt;
}

std::uint16_t port_of(int fd) {
  nk::SocketAddress address;
  address.length = sizeof address.storage;
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&address.storage), &address.length) != 0) {
    nk::throw_errno("getsockname");
  }
  return address.port();
}

std::string result(const Attempt& attempt) {
  return attempt.error == 0 ? "ok" : std::strerror(attempt.error);
}

void play(const std::string& title, bool old_reuses, bool new_reuses) {
  Attempt old_server = start_server(0, old_reuses);
  if (old_server.error != 0) throw std::runtime_error("no free port");
  const std::uint16_t port = port_of(old_server.door.get());
  {
    nk::UniqueFd visitor = nk::tcp_connect("127.0.0.1", port);
    nk::UniqueFd conversation(::accept4(old_server.door.get(), nullptr, nullptr, SOCK_CLOEXEC));
    if (!conversation) nk::throw_errno("accept");
    conversation.reset();   // the server hangs up first ...
    visitor.reset();
  }
  old_server.door.reset();   // ... and stops
  const Attempt new_server = start_server(port, new_reuses);
  std::cout << title << result(new_server) << "\n";
  if (new_server.error == 0) {
    std::cout << "a second one beside it:   " << result(start_server(port, new_reuses)) << "\n";
  }
}

int main() {
  try {
    play("option in neither:        ", false, false);
    play("only in the new server:   ", false, true);
    play("only in the old server:   ", true, false);
    play("in both:                  ", true, true);
  } catch (const std::exception& problem) {
    std::cerr << "restart: " << problem.what() << "\n";
    return 1;
  }
}
```

- `start_server` returns the error in place of throwing it. Here the failure is what we came to see.
- `play` lets the kernel choose the port (lesson 2). So the demo can run twice in a row and never trips over its own notes.
- `conversation.reset()` comes before `visitor.reset()`. The server hangs up first, and the note is on its side.
- If the restart works, a second server tries the same port *beside* the running one.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m08/restart
option in neither:        Address already in use
only in the new server:   Address already in use
only in the old server:   Address already in use
in both:                  ok
a second one beside it:   Address already in use
```

Read it line by line:

1. That is lesson 8.
2. You notice the problem, add the option, start the new version, and get **the same error**. Many people conclude here that the option doesn't work, and take it out again. The old version left the note. Wait a minute, once, and from then on it works.
3. The new server has to ask as well.
4. Both have it, and the restart works at once.
5. A port with somebody at the desk stays taken.

So the option belongs into a server **from its first version on**. In this course you write it once, in the lab, in `tcp_listen`, and every TCP server that you build with it has the option. It is a remedy for TCP's notes only. UDP leaves none, and in module 10 you leave the option out.

> **Common mistake:** Putting `sleep 60` into the start script, or moving to port 5051 "for now". The first makes every update a minute longer. With the second, no client finds the server any more.

## Who is it this time?

"Address already in use" now means nearly always that a program is running. `ss` with `-p` names it. We started `whose_problem` in window A, and then once more in window B:

```text
$ ./build/m08/whose_problem 5050 sturdy
whose_problem: bind 127.0.0.1:5050: Address already in use
$ ss -tlnp 'sport = :5050'
State  Recv-Q Send-Q Local Address:Port Peer Address:Port Process
LISTEN 0      64         127.0.0.1:5050      0.0.0.0:*    users:(("whose_problem",pid=2550433,fd=3))
```

The program, its process number, and its descriptor. Here it is our own server from window A. So we go to that window and press Ctrl-C, and then the port is free. The process number is a different one each time, so never copy one from a lesson into a command that ends programs. (For programs of other users, `-p` needs `sudo`.)

> **Coming from C#:** `TcpListener` sets this option for you on Linux. That is why you may never have met the problem there. In C++ your own library has to do it, and from the lab on it does.

> **Pi 4B limit:** In module 21 your device starts by itself again after a crash, within a second or two. With the option it is back before anybody notices. Without it, each of these quick starts would fail for a minute, and the system would give up after a few of them.

> **On the bench:** Take the option out of `door.hpp`, build again, start `visitor_book 5050`, and let three visitors come. Then start it once more at once. Put the line back, build, and start it again. Does it work? (Think of line 2 of the output.) If it is running at the end, stop it with Ctrl-C.

## Check yourself

1. The option is set, and `bind` still says "Address already in use". Name the two usual reasons.

<details><summary>Answer</summary>Somebody is listening at the port; <code>ss -tlnp</code> shows who. Or the note comes from a server without the option, for example from the version that you ran a moment ago; <code>ss -tan state time-wait</code> shows it, and it goes away by itself. If both lists are empty, think of the locked door from lesson 1: a program that has called <code>bind</code> and not yet <code>listen</code> holds the port, and appears in neither.</details>

2. `bind` has failed. You set the option now and call `listen`. What do you get?

<details><summary>Answer</summary>A server at a wrong place. The option can't change the answer that <code>bind</code> has given. It takes a new <code>bind</code>. And <code>listen</code> without a successful <code>bind</code> takes any free port at <code>0.0.0.0</code> (lesson 2).</details>

3. Why doesn't Linux let two servers with the option listen at the same address and port?

<details><summary>Answer</summary>Then a visitor would land with one of them by chance, and a forgotten old copy would never be noticed. (There is another option for programs that want exactly that. We don't need it.)</details>

## Recap

- With `SO_REUSEADDR`, set before `bind`, a server gets its port back in spite of its notes in TIME_WAIT.
- It doesn't let two servers listen at the same address and port.
- The old server must have had it, too. So set it from the first version on.

Your server starts, survives and comes back. Everything that is left is one weakness, and no option helps against that one.
