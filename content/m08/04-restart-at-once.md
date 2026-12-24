# Restart at once: TIME_WAIT and SO_REUSEADDR

**Where we are.** After lesson 3 your server can be reached from where you choose. But since lesson 2 you have had to take a new port for every run. Use the old one, and you get "Address already in use", although `ps` shows that nothing is running. This lesson explains who is still using the port, why that is a good idea, and which single option every server should set.

## The clerk who stays a little longer

Two offices have finished their business by letter. One writes "that is all, goodbye". The other answers "goodbye to you too". The first office now has a small problem. Was its confirmation of that last letter delivered? If not, the other side will write again. So one clerk stays at the desk for a while, ready to answer a repeated goodbye.

TCP does the same, and the clerk is the kernel. The program is long gone. The kernel keeps a note about the finished connection.

> **Key term — TIME_WAIT:** the state of a connection that is over but not yet forgotten. It belongs to the side that closed *first*. On Linux it lasts 60 seconds.

The note has two purposes:

- If the last confirmation was lost, somebody must be there to repeat it.
- A delayed packet from the old conversation must not be mistaken for part of a new one that happens to use the same four numbers. After 60 seconds, stragglers are gone.

```text
   server closes first             client
   -------------------             ------
   close()  ----- goodbye ------->
            <---- goodbye --------  close()
            ----- confirmed ----->  forgotten at once
   TIME_WAIT
   60 seconds...
   forgotten
```

If the client closes first, the waiting happens on the client's side. There it does no harm: the client had an ephemeral port, and next time the kernel picks another one. A server has no such freedom. Its port number is the one thing that must not change.

### When does the server close first?

More often than you would think:

- The server says goodbye after answering, like `visitor_book` in lesson 2.
- The server drops a client that stays silent too long.
- You press Ctrl-C while a client is connected. The kernel closes all the sockets of a program that ends, so your server hung up first.

The third one is what bites you while you develop.

## The option

By default, `bind()` refuses a port as long as any note about it exists. That is very careful, more careful than a server needs. The option `SO_REUSEADDR` relaxes the rule:

| Situation on port 5050 | plain `bind()` | with `SO_REUSEADDR` |
|---|---|---|
| nothing | ok | ok |
| old connections in TIME_WAIT | refused | **ok** |
| another program is *listening* | refused | refused |

The last row is important. The option does not let two servers share a port, so you still find out when an old copy of your program is running. It only ignores the notes.

The option must be set after `socket()` and before `bind()`. Afterwards it is too late, because `bind()` is the call that does the checking.

There is a detail that surprises people. On Linux, the *old* connection must have belonged to a socket with the option as well. A server that adds `SO_REUSEADDR` today still has to wait a minute after yesterday's version without it. So set it always, from the first version on. It costs nothing. You will see this for yourself under "Run it".

> **Common mistake:** "Solving" the error by changing the port number, or by putting `sleep 60` in a start script. The first breaks every client, and the second keeps your device dead for a minute after each update. A device that restarts itself must be back at once.

## See it in C++

`demos/restart.cpp` plays "stop and start again" twice in one program. It is server and client at once, which works because the kernel holds the finished connection in the queue until we accept it.

```cpp
// Plays "server stops, server starts again" twice: without and with SO_REUSEADDR.
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

// Tries to start a server. Returns 0, or the errno value that stopped it.
int start_server(nk::UniqueFd& listener, std::uint16_t port, bool reuse) {
  listener.reset(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!listener) return errno;
  const int on = 1;
  if (reuse && ::setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) {
    return errno;
  }
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) return errno;
  if (::listen(listener.get(), 64) < 0) return errno;
  return 0;
}

std::string result(int error) { return error == 0 ? "ok" : std::strerror(error); }

void play(std::uint16_t port, bool reuse) {
  std::cout << (reuse ? "with" : "without") << " SO_REUSEADDR, port " << port << "\n";
  nk::UniqueFd listener;
  const int error = start_server(listener, port, reuse);
  std::cout << "  first start:           " << result(error) << "\n";
  if (error != 0) return;   // a run of this demo less than a minute ago is still in the way
  {
    // One client visits. The server hangs up first, then the client does.
    nk::UniqueFd visitor = nk::tcp_connect("127.0.0.1", port);
    nk::UniqueFd conversation(::accept(listener.get(), nullptr, nullptr));
    if (!conversation) nk::throw_errno("accept");
    conversation.reset();
    visitor.reset();
  }
  listener.reset();   // the server stops
  std::cout << "  restart at once:       " << result(start_server(listener, port, reuse)) << "\n";
  nk::UniqueFd rival;
  if (reuse) {
    std::cout << "  second server as well: " << result(start_server(rival, port, reuse)) << "\n";
  }
}

int main() {
  try {
    play(5061, false);
    play(5062, true);
  } catch (const std::exception& problem) {
    std::cerr << "restart: " << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on)` has the same shape as the timeout options from module 07: the level, the option's name, a pointer to the value, its size. The value is an `int`, and 1 means on.
- `start_server` returns `errno` instead of throwing. Here a failure is the result we want to print, not a problem.
- `conversation.reset()` comes before `visitor.reset()`. That order puts TIME_WAIT on the server's side. Swap the two lines, build again, and the plain restart works as well.
- `listener.reset()` stops the server. The note survives it, because the note is about the *conversation*.
- `rival` tries to listen on the port while the restarted server is still listening.

> **Coming from C#:** `TcpListener` sets this kind of option for you on Linux, so you may never have met the problem. In C++ nothing is done behind your back. That is more typing, and it is why your own library will do it in one place.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m08/restart
without SO_REUSEADDR, port 5061
  first start:           ok
  restart at once:       Address already in use
with SO_REUSEADDR, port 5062
  first start:           ok
  restart at once:       ok
  second server as well: Address already in use
```

Now, without waiting, look for the notes:

```text
$ ss -tan state time-wait '( sport = :5061 or sport = :5062 )'
Recv-Q Send-Q Local Address:Port Peer Address:Port
0      0          127.0.0.1:5062    127.0.0.1:47736
0      0          127.0.0.1:5061    127.0.0.1:36538
```

No program owns these entries. `sport` is the port on our side, and it is the server's port in both lines. Both ports have a note, and yet 5062 could be opened again.

Run the demo a second time within a minute:

```text
pi@sentinel:~/course/code $ ./build/m08/restart
without SO_REUSEADDR, port 5061
  first start:           Address already in use
with SO_REUSEADDR, port 5062
  first start:           ok
  restart at once:       ok
  second server as well: Address already in use
```

Port 5061 is now blocked for the *next run of the program* too. That is exactly the experience from the beginning of this lesson.

Does it help to add the option now? The demo of lesson 5, `one_at_a_time`, always sets it. Still within the minute, start it on both ports. Leave the second one with Ctrl-C:

```text
pi@sentinel:~/course/code $ ./build/m08/one_at_a_time 5061
one_at_a_time: bind: Address already in use
pi@sentinel:~/course/code $ ./build/m08/one_at_a_time 5062
echo server on 127.0.0.1:5062
^C
```

The new program is the same in both cases. The difference is the old connection. On 5062 it belonged to a server with the option, on 5061 it did not. Wait a minute, and 5061 works again.

> **On the bench:** Repeat the `ss` command every ten seconds or so: `watch -n 10 "ss -tan state time-wait"`. Leave it with Ctrl-C when the entries have gone. The Pi's green LED is not involved here, but the reason to care is: from module 21 on, the device restarts itself after a crash or an update, and nobody is there to wait a minute and try again.

### Which "in use" is it?

The message is the same for a leftover note and for a living rival. Ask `ss`:

| Command | If it shows your port | Meaning |
|---|---|---|
| `ss -ltnp 'sport = :5050'` | a LISTEN line, with a program name | a server is running: stop it |
| `ss -tan state time-wait 'sport = :5050'` | an entry | only a note: set the option |

`-p` shows the program's name and process number for your own programs. For other users' programs it needs `sudo`.

## Check yourself

1. A client sends `quit`, the server answers and closes, then the client closes. Which side has TIME_WAIT?
<details><summary>Answer</summary>The server, because it closed first.</details>

2. Your server sets `SO_REUSEADDR`, and `bind()` still says "Address already in use". What is the likely reason?
<details><summary>Answer</summary>Something is listening on the port right now, probably an earlier copy of your server in another window. <code>ss -ltnp</code> shows which.</details>

3. Would it help to set the option after `bind()` has failed?
<details><summary>Answer</summary>Only if you then call <code>bind()</code> again. The option changes the check that <code>bind()</code> makes, so it has to be there first.</details>

## Recap

- The side that closes first keeps the connection in TIME_WAIT, for 60 seconds on Linux.
- `SO_REUSEADDR`, set before `bind()`, lets a server restart at once. It does not let two servers share a port.
- Set it in every server from the first version on.

Your server now starts, answers and restarts reliably. One weakness is left, and it cannot be fixed with an option.
