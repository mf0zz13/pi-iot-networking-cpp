# Lab walkthrough: the LED command server

Keep your own version open beside this text. If your tests pass and your code looks different, compare the reasons and not the letters. The complete solution is in `m08-tcp-servers/lab/solution`. The failure messages below are real: each wrong version was built and tested on a Pi 4B.

## The idea behind it

There are three layers, and each one knows as little as possible. The header knows sockets and no commands. `run_command` knows commands and no sockets. `serve_forever` knows only that there are clients, and that some of them go wrong.

## TODO 1 and 2: tcp_listen

```cpp
const SocketAddress address = resolve(bind_address, port, SOCK_STREAM).front();
const std::string what = "bind " + address.to_string();   // before the call: it may change errno
UniqueFd fd(::socket(address.family(), SOCK_STREAM | SOCK_CLOEXEC, 0));
if (!fd) throw_errno("socket");

const int on = 1;
if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) throw_errno("SO_REUSEADDR");
if (::bind(fd.get(), address.data(), address.length) < 0) throw_errno(what);
if (::listen(fd.get(), backlog) < 0) throw_errno("listen");
return fd;
```

The first line was given. The descriptor has an owner from its first moment, so you don't have to think of `close` on any of the three ways out.

**A wrong version people write:** the option behind `bind`, or not at all. The first start always works, and so this mistake lives long. The test hangs up first, stops, and starts again:

```text
  FAIL  TODO 1: a server can restart at once on the same port
        restarting failed (bind 127.0.0.1:49835: Address already in use):
        set SO_REUSEADDR before bind()
```

**The hidden one:** the text is made where it is needed.

```cpp
if (::bind(...) < 0) throw_errno("bind " + address.to_string());   // too late
```

C++ makes the argument first, and only then does `throw_errno` read `errno`. In between, `to_string()` calls `getnameinfo`. That function may change `errno`, also when it succeeds. In the test it does:

```text
  FAIL  TODO 2: the reason survives, even if making the text changes errno
        expected a system_error "bind 127.0.0.1:34351: Address already in use",
        but got "bind 127.0.0.1:34351: Inappropriate ioctl for device"
```

On your Pi this version may work for years. Then one day a log tells you something about an ioctl, and you look for a fault in the breadboard. (This library had the same mistake in it for a while. That is why there is a test for it.)

| Wrong version | What the test says |
|---|---|
| no `bind` | `bound_to(nk::tcp_listen(0)) was 0.0.0.0, expected 127.0.0.1` |
| no `listen` | `the socket is not listening: who calls it gets "Connection refused"` |
| `AF_INET` in place of `address.family()` | `for the address ::1, socket() must be called with AF_INET6` |
| `setsockopt` called, and its result ignored | `expected a system_error "SO_REUSEADDR: No buffer space available", but got no exception` |
| `SO_REUSEPORT`, because it sounds similar | `expected a system_error "bind 127.0.0.1:47673: Address already in use", but got no exception` |

The first one is the most dangerous. Everything works, and your server is open to the whole network (lesson 2). `SO_REUSEPORT` is the option that lets two servers share a port. Then nobody notices a forgotten old copy.

## TODO 3: tcp_accept

```cpp
while (true) {
  SocketAddress peer;
  peer.length = sizeof peer.storage;   // in: the space we have. out: the size of the address
  // accept4 sets close-on-exec at once; plain accept() does not pass it on to the new socket.
  UniqueFd fd(::accept4(listen_fd, reinterpret_cast<sockaddr*>(&peer.storage), &peer.length,
                        SOCK_CLOEXEC));
  if (fd) return {std::move(fd), peer};
  // ECONNABORTED: a client gave up while it was still in the queue. That is the client's
  // problem and must not stop the server.
  if (errno != EINTR && errno != ECONNABORTED) throw_errno("accept");
}
```

`peer` is made inside the loop, so each attempt has a fresh length. The result is a struct with two members. The caller can't forget to close the descriptor, and can't mix up which address belongs to which conversation.

| Wrong version | What the test says |
|---|---|
| no length | `accepted.peer.to_string() was (unknown address), expected 127.0.0.1:59786` |
| the length set once, in front of the loop | `after a failed attempt the client's address was (unknown address). Set the length before EVERY accept4()` |
| every error thrown | `tcp_accept threw "accept: Software caused connection abort", but this was not the server's problem` |
| every error repeated | `still not finished after 10 seconds. Does tcp_accept try again after every error?` |
| `accept` in place of `accept4` | `the conversation does not inherit the flag. Use accept4() with SOCK_CLOEXEC` |

The second row comes from a test that is stricter than Linux. When `accept4` fails, Linux leaves the length as it was (`man 2 accept`), so on your Pi this version would work. The `accept4` of the tests puts a 0 there, to make the habit visible. It costs one line, and lesson 4 describes a case in which you need it.

The third and the fourth are the two opposite answers to "whose problem is it?". Both are wrong, because the answer depends on the error.

You won't see `ECONNABORTED` often. We tried to provoke it, with a client that breaks off while it sits in the queue. Our Linux handed out the connection all the same, and the first `recv` reported "Connection reset by peer". The manual allows both. The tests therefore have an `accept4` of their own that can play a bad day.

## TODO 4: local_port

```cpp
SocketAddress address;
address.length = sizeof address.storage;
if (::getsockname(fd, reinterpret_cast<sockaddr*>(&address.storage), &address.length) < 0) {
  throw_errno("getsockname");
}
return address.port();
```

The same pattern once more: offer room, say how much, have it filled. Your `port()` from module 07 turns the bytes round. Whoever reads the field directly gets this answer:

```text
  FAIL  TODO 4: local_port tells the port on our side, for a listener and for a caller
        local_port returned 11652, but the port is 33837: think of the byte order
```

11652 is 0x2D84, and 33837 is 0x842D.

## TODO 5: run_command

```cpp
const std::vector<std::string> words = split_words(line);

if (words.size() == 3 && words[0] == "led") {
  nk::OutputPin* const led = find_led(bench, words[1]);
  if (led == nullptr) return "ERR no such led";
  if (words[2] != "on" && words[2] != "off") return "ERR say on or off";
  led->set(words[2] == "on");
  return "OK " + words[1] + " " + words[2];
}
if (words.size() == 1 && words[0] == "status") {
  const auto state = [](const nk::OutputPin& led) { return led.get() ? "on" : "off"; };
  return std::string("OK red=") + state(*bench.red) + " yellow=" + state(*bench.yellow) +
         " green=" + state(*bench.green);
}
if (words.size() == 1 && words[0] == "temp") {
  try {
    const nk::Reading reading = bench.temperature->read();
    std::ostringstream reply;
    reply << "OK " << std::fixed << std::setprecision(1) << reading.value << ' ' << reading.unit;
    return reply.str();
  } catch (const std::exception&) {   // a loose wire is no reason to hang up on the client
    return "ERR sensor failed";
  }
}
if (words.size() == 1 && words[0] == "quit") return kGoodbye;
return "ERR unknown command";
```

**First check everything, then act.** `led->set` is reached only when all three words are good. The usual shortcut leaves out the check of the last word, because "everything that isn't on is off":

```text
        run_command("led red maybe", bench) was OK red maybe, expected ERR say on or off
```

The red LED is off now, although nobody wanted that. With a heater, "I didn't understand you" and "off" are two different things.

**`status` asks the pins.** It calls `get()`, and doesn't remember what was ordered last. If something else switches an LED, a program that remembers tells you old news.

**The number of words comes first.** If you ask for `words[0]` alone, an empty line reaches into an empty vector. In our run the test program ended without a word, with a segmentation fault. That is the case for `SAN=1`.

**The inner `try`** answers the question from lesson 7, check 1. The sensor sits on jumper wires, and jumper wires come loose. That isn't the client's fault, so the client gets a proper answer and may stay.

## TODO 6: serve_client

```cpp
nk::set_io_timeout(fd, idle);
while (const std::optional<std::string> line = read_line(fd)) {
  const std::string reply = run_command(*line, bench);
  nk::send_all(fd, nk::as_bytes(reply + "\n"));
  if (reply == kGoodbye) return;
}
```

There are three ways out. The client hangs up, and `read_line` returns `nullopt`. The client says `quit`, gets its answer, and we return. Or something is wrong, and an exception passes through. The function doesn't catch it, because only the caller knows what to do next.

| Wrong version | What the test says |
|---|---|
| no `"\n"` | `was OK red onOK red=on yellow=off green=offERR unknown commandOK red off` |
| return before the reply to `quit` is sent | `conversation("status\nquit\n") was OK red=off yellow=off green=off` |
| no return after `quit` | `After "OK bye", serve_client must return` |
| no time limit | `serve_client must call nk::set_io_timeout(fd, idle) before it reads` |

Look at the first one. All the replies are there, and nobody can tell where one of them ends. A client that waits for the end of the line waits for ever. Both sides have to agree on where a message ends, and that is the whole of module 09.

## TODO 7: serve_forever

```cpp
while (true) {
  // Outside the try: if accepting itself fails, the server is broken and must say so.
  const nk::Accepted client = nk::tcp_accept(listener);
  const std::string peer = client.peer.to_string();
  std::cout << peer << " connected" << std::endl;
  try {
    serve_client(client.fd.get(), bench, idle);
    std::cout << peer << " finished" << std::endl;
  } catch (const std::exception& problem) {
    std::cout << peer << " dropped: " << problem.what() << std::endl;
  }
}
```

The `try` surrounds one visit. With one `try` around the whole loop, the first rude client ends the server:

```text
  FAIL  the server survives bad clients
        after a client that broke the connection, the next one was refused or cut off: the server has ended.
        Does serve_forever catch the exceptions of each client?
```

If you catch only `std::system_error`, you get the same message for `a client that sent an endless line`. That one is a `ParseError`.

And the version that means too well, with `tcp_accept` inside the `try`:

```text
  FAIL  TODO 7: a broken listener ends the server
        serve_forever printed 1000 lines, and still goes round and round.
        Is tcp_accept inside the try? Then a broken listener is retried for ever.
```

A server that can't accept anybody should end with a clear message. In module 21 the system starts it again.

## A test for a weakness

One of the tests is strange. It checks that something does *not* work:

```cpp
second.say("status\n");
CHECK_EQ(second.hear(300ms), "(no answer)");
```

That is lesson 10, as a test. The behaviour follows from the design, and whoever changes the design should notice. In module 12 you change it, and then the second client gets its answer.

## Where this header goes next

`nk/tcp_server.hpp` is finished. The later modules use it as it is:

| Module | Uses it for |
|---|---|
| 09 | real messages in both directions, in place of `read_line` |
| 12 and 13 | the same door, with many conversations at once |
| 15 | a web page that your Pi serves itself |
| 16 | the same server with encryption. Then `0.0.0.0` can be defended |

And `tcp_listen(0)` together with `local_port()` stands in nearly every network test from now on.

Keep one question from this module: **whose problem is it?** It decides where your `try` goes, in this server and in every other one.
