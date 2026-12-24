# Lab walkthrough: the LED command server

You now have both halves of TCP: module 07 calls, module 08 answers. If `./check.sh 08` passes with and without `SAN=1`, your version is right, even if it looks different. Compare the decisions. The full reference solution is in `m08-tcp-servers/lab/solution`.

## TODO 1 and 2: tcp_listen

```cpp
  const SocketAddress address = resolve(bind_address, port, SOCK_STREAM).front();
  UniqueFd fd(::socket(address.family(), SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) throw_errno("socket");

  const int on = 1;
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) throw_errno("SO_REUSEADDR");
  if (::bind(fd.get(), address.data(), address.length) < 0) throw_errno("bind " + address.to_string());
  if (::listen(fd.get(), backlog) < 0) throw_errno("listen");
  return fd;
```

The descriptor has an owner from its first moment. If `bind` fails, `throw_errno` leaves the function, and the destructor closes the socket. You do not have to think about it in any of the three error paths. That is what `UniqueFd` was built for in module 02.

**Why the address comes from `resolve`.** The function works for IPv4 and IPv6 without knowing which it got. The family from the address goes into `socket()`, and the length into `bind()`.

**Why the error includes the address.** On a device you read the log later, without the source code beside you. `bind 0.0.0.0:80: Permission denied` answers the first question before you ask it.

**A wrong version people write:** setting the option after `bind`, or not at all.

```cpp
  if (::bind(...) < 0) throw_errno("bind");
  ::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);   // too late
```

This works perfectly on the first start, which is why the mistake survives so long. The test "a server can restart at once" makes the server hang up first, stops it and starts it again (the message is broken into two lines here):

```text
FAIL  TODO 1: a server can restart at once on the same port
      restarting failed (bind 127.0.0.1:46869: Address already in use):
      set SO_REUSEADDR before bind()
```

If you forgot `listen`, all later calls fail: clients get "Connection refused", because a socket that is only bound has a name but no door.

## TODO 3: tcp_accept

```cpp
  while (true) {
    SocketAddress peer;
    peer.length = sizeof peer.storage;   // in: the space we have. out: the size of the address
    UniqueFd fd(::accept4(listen_fd, reinterpret_cast<sockaddr*>(&peer.storage), &peer.length,
                          SOCK_CLOEXEC));
    if (fd) return {std::move(fd), peer};
    if (errno != EINTR && errno != ECONNABORTED) throw_errno("accept");
  }
```

`peer` is declared inside the loop, so its length is fresh for every attempt. Declare it outside, and a second attempt might start with a changed length.

The return value is a struct with two members. `fd` must be moved, because a `UniqueFd` has exactly one owner. The caller cannot forget to close the descriptor, and it cannot confuse which address belongs to which conversation.

**A wrong version:** leaving out the length. The connection works, so everything looks fine until you read the log:

```text
accepted.peer.to_string() was (unknown address), expected 127.0.0.1:37386
```

**Another one:** treating every error alike.

```cpp
    if (!fd) throw_errno("accept");
```

The test sends a signal to the waiting server and gets `tcp_accept threw "accept: Interrupted system call"`. **And the opposite:** going round again after *every* error. Then a broken listener keeps the function busy for ever. The test calls `tcp_accept(-1)` and stops you after ten seconds: `Does tcp_accept try again after every error?`

The case `ECONNABORTED` is in the requirements, but no test covers it. We tried: a client that connects and breaks off while it stands in the queue. Our Linux handed us that connection anyway, and the first `recv` then failed with "Connection reset by peer". The manual page allows both, so the code handles both. When code cannot be tested, read it twice.

## TODO 4: local_port

```cpp
  SocketAddress address;
  address.length = sizeof address.storage;
  if (::getsockname(fd, reinterpret_cast<sockaddr*>(&address.storage), &address.length) < 0) {
    throw_errno("getsockname");
  }
  return address.port();
```

It is the same pattern as in `accept4`: offer space, say how much, get it filled. `port()` from module 07 does the byte order. If you read the port field yourself and forgot `ntohs`, the first test tells you:

```text
TODO 4: local_port returned 13226, but the port is 43571: think of the byte order
```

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

Three decisions are worth a look.

**Text in, text out.** The function knows nothing about sockets. That is why its tests need no network, and why you could finish it before the server existed. When a function is hard to test, ask first whether it knows too much.

**Check everything, then act.** `led->set()` runs only when all three words are known to be good. The common shortcut is this:

```cpp
    led->set(words[2] == "on");          // "maybe" switches the LED off!
```

With it, any unknown word means "off". The test sends `led red maybe` and expects an `ERR`. With an LED this is a detail. With a heater, "I did not understand you" and "off" are very different answers.

**`status` asks the pins.** It calls `get()` instead of remembering the last command. There is one source of truth, and that is the hardware.

The local `try` is there because the sensor's trouble is not the client's trouble. The TMP102 sits on jumper wires, and jumper wires come loose. Without the `try`, the exception would leave `serve_client`, and the client would be thrown out for asking a sensible question.

## TODO 6: serve_client

```cpp
  nk::set_io_timeout(fd, idle);
  while (const std::optional<std::string> line = read_line(fd)) {
    const std::string reply = run_command(*line, bench);
    nk::send_all(fd, nk::as_bytes(reply + "\n"));
    if (reply == kGoodbye) return;
  }
```

The loop has three ways out. The client hangs up: `read_line` gives `nullopt`. The client says quit: the reply is sent *first*, then we return. Anything abnormal: an exception passes through. The function neither catches nor prints, because only its caller knows what should happen next.

**Wrong versions and their symptoms:**

| Mistake | What the tests report |
|---|---|
| no `+ "\n"` | `first.ask(…) was (no answer)`: the client waits for the end of a line |
| no return after `quit` | `first.hear() was (no answer), expected (closed)` |
| no timeout | `serve_client must call nk::set_io_timeout(fd, idle)` |

The first one is instructive. The bytes have arrived, and still the client sees "no answer". Both sides must agree where a message ends. That sentence is the whole of module 09.

## TODO 7: serve_forever

```cpp
  while (true) {
    const nk::Accepted client = nk::tcp_accept(listener);
    std::cout << client.peer.to_string() << " connected" << std::endl;
    try {
      serve_client(client.fd.get(), bench, idle);
      std::cout << client.peer.to_string() << " finished" << std::endl;
    } catch (const std::exception& problem) {
      std::cout << client.peer.to_string() << " dropped: " << problem.what() << std::endl;
    }
  }
```

The `try` surrounds one visit. Put it around the whole loop, and the first rude client ends the server. The test for that connects another client afterwards and gets "Connection refused".

The opposite mistake is to pull `tcp_accept` *into* the `try`. No test catches it, but think it through. If the listener is broken, `tcp_accept` throws at once, the `catch` prints a line, the loop goes round, and it throws again. The server then uses a full core and prints thousands of lines per second. A server that cannot accept should end with a message. In module 21, systemd will restart it.

## What you felt

If you did step 3 on the bench, you typed `led green on` and nothing happened for up to 30 seconds. The last test, "one at a time", records this behaviour on purpose:

```cpp
  second.say("status\n");
  CHECK_EQ(second.hear(300ms), "(no answer)");
```

It is a strange test. It checks a weakness. It is there because the behaviour follows from the design and you should know it exactly. A shorter idle time makes the pain shorter and adds a new one for people who type slowly. The cure is to stop waiting for one client only. Module 12 does it with threads, module 13 with one thread that asks the kernel who is ready.

## Where this header goes from here

`nk/tcp_server.hpp` will not change again.

| Module | Uses it for |
|---|---|
| 09 | commands and telemetry as real messages, instead of `read_line` |
| 12, 13 | the same listener, with many clients at once |
| 15 | an HTTP server on the Pi |
| 16 | the same server behind TLS, so that `0.0.0.0` becomes defensible |
| 22 | Sentinel's local status page |

And `tcp_listen(0)` with `local_port()` will be in nearly every network test from here on.
