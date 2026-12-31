# Interrupted

**Where we are.** `patience` from lesson 8 copes with data, with the end, and with silence. Did you try the last sentence of that lesson? The program is dead, and the network had nothing to do with it. This lesson repairs that, once for `recv` and `send`, and once more for `connect`, which is special.

## A knock at the door

You are on the phone and waiting for somebody to come back to the line. There is a knock at your door. You look up, and it was nothing. Then you go on waiting. You don't hang up because somebody has knocked.

> **Key term — signal:** a short notice that the kernel delivers to a running program. Ctrl-C sends one, and so do Ctrl-Z and `fg`.

If a signal arrives while a system call is waiting, the call can come back early. It returns -1, and `errno` is `EINTR`: "interrupted". You know it from module 01, and from `poll` in module 03. Nothing has been lost, and nothing is broken.

This is what happened. Window A runs `nc -l 9000`:

```text
$ ./build/m07/patience 127.0.0.1 9000 1500
^Z
[1]+  Stopped                 ./build/m07/patience 127.0.0.1 9000 1500
$ fg
./build/m07/patience 127.0.0.1 9000 1500
after 2910 ms: patience: recv: Interrupted system call
```

Ctrl-Z stopped the program, and `fg` woke it up. Waking up is a signal, too. It cut `recv` short, `patience` took `EINTR` for an error like any other, and gave up a good connection.

Try the same with `chunks` from lesson 6, and nothing happens. It goes on waiting. Its socket has no time limit, and then Linux starts `recv` again by itself. **With a time limit on the socket it doesn't, and your program gets the `EINTR`.** So the mistake sleeps in a program until somebody adds a timeout, and that is a good idea otherwise.

## For recv and send: ask again

The repair is the loop that you wrote for `read` in module 03:

```cpp
ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
while (received < 0 && errno == EINTR) {
  received = ::recv(fd, buffer.data(), buffer.size(), 0);
}
```

For `send` it is the same. Each new call gets the full time limit again. So an interrupted wait can take longer than the limit says, and for "give up after about two seconds" that doesn't matter.

## For connect: don't ask again

`connect` is different. When a signal cuts it short, the kernel **goes on calling in the background**. The number is dialled already. What does a second `connect` on the same socket do? The standard says that it may fail with "Operation already in progress". So we don't dial again. We wait for the result of the first call:

```text
 connect() ---- -1, EINTR
                  |
                  |   the kernel goes on calling
                  v
 poll(POLLOUT) -- the attempt is over, well or badly
                  |
                  v
 getsockopt(SO_ERROR) -- puts the result into a variable:
                         0           connected
                         otherwise   the errno value
```

`poll` you know. So far you asked it for `POLLIN`, "tell me when I can read". `POLLOUT` means "tell me when I needn't wait before writing". While a socket is calling, you would have to wait. When the call has ended, you needn't. That holds for a failed call, too: a `send` would come back at once, with an error. So `POLLOUT` says **that** the call has ended, and not **how**.

The kernel keeps the how for you, in the socket. `SO_ERROR` is one more socket option, and this time you read it, with `getsockopt()`.

## See it in C++

`demos/interrupted.cpp` calls an address, and finishes the call, whatever happens:

```cpp
// Calls an address, and finishes the call although a signal has interrupted it.
//   interrupted IP PORT        press Ctrl-Z while it waits, then type fg
#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
#include <chrono>
#include <cstring>
#include <exception>
#include <iostream>

#include "call.hpp"

using Clock = std::chrono::steady_clock;

// The kernel goes on connecting after EINTR. Waits for the end, and returns 0 or the errno value.
int finish_connect(int fd) {
  pollfd waiter{fd, POLLOUT, 0};   // "tell me when I can write": then the attempt is over
  while (::poll(&waiter, 1, -1) < 0) {
    if (errno != EINTR) return errno;
  }
  int result = 0;
  socklen_t length = sizeof result;
  if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &result, &length) != 0) return errno;
  return result;
}

int main(int argc, char** argv) {
  const auto ip = argc == 3 ? nk::Ipv4Addr::parse(argv[1]) : std::nullopt;
  if (!ip) {
    std::cerr << "usage: interrupted IP PORT\n";
    return 2;
  }
  try {
    sockaddr_in peer{};
    peer.sin_family = AF_INET;
    peer.sin_port = htons(static_cast<std::uint16_t>(parse_number(argv[2], 1, 65535)));
    peer.sin_addr.s_addr = htonl(ip->value);

    const nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
    if (!fd) nk::throw_errno("socket");
    const timeval half_a_minute{30, 0};   // only with a time limit does Ctrl-Z interrupt a connect
    if (::setsockopt(fd.get(), SOL_SOCKET, SO_SNDTIMEO, &half_a_minute, sizeof half_a_minute) != 0) {
      nk::throw_errno("SO_SNDTIMEO");
    }

    const auto start = Clock::now();
    int error = ::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) == 0 ? 0 : errno;
    if (error == EINTR) {
      std::cout << "connect: " << std::strerror(error) << std::endl;
      error = finish_connect(fd.get());
    }
    const auto waited = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
    std::cout << "after " << waited.count() << " ms: " << (error == 0 ? "connected" : std::strerror(error)) << "\n";
    return error == 0 ? 0 : 1;
  } catch (const std::exception& problem) {
    std::cerr << "interrupted: " << problem.what() << "\n";
    return 1;
  }
}
```

- `finish_connect` holds the two steps from the picture. `poll` itself can be interrupted as well, and it may be repeated.
- The -1 in `poll` means "wait without a limit". The kernel ends the attempt by itself some time, so this wait has an end.
- `getsockopt` fills in `result`. It wants the address of a length, because it may write less than there is room for.
- Two different numbers can be 0 here. The one that `getsockopt` **returns** says whether we could read the option. The one that it writes into `result` says how the call ended. Only the second one tells you whether you are connected.
- With `SO_SNDTIMEO` on the socket, even Ctrl-Z and `fg` interrupt a `connect`. Without it Linux goes on by itself, as with `recv`. We set it here only to be able to see the case.

## Run it

Take an address in your own network that nobody has. Then the call takes three seconds, and you have time to press Ctrl-Z and type `fg`. We pressed Ctrl-Z after one second, and typed `fg` one second later:

```text
$ ./build/m07/interrupted 192.168.1.99 9000
^Z
[1]+  Stopped                 ./build/m07/interrupted 192.168.1.99 9000
$ fg
./build/m07/interrupted 192.168.1.99 9000
connect: Interrupted system call
after 3048 ms: No route to host
```

And without any key:

```text
$ ./build/m07/interrupted 192.168.1.99 9000
after 3065 ms: No route to host
```

The same answer after the same three seconds. The interruption has cost nothing, and the kernel really went on calling while the program was stopped.

Count from `fg`: the result came one second later, and not three. The three seconds belong to the kernel's call, and that clock runs on while your program stands still. `poll` waits only for what is left of the call.

`strace` shows the two steps in the interrupted run. The lines are shortened:

```text
connect(3, {… "192.168.1.99"}, 16)   = -1 EINTR
ppoll([{fd=3, events=POLLOUT}], …)   = 1
      revents=POLLOUT|POLLERR|POLLHUP
getsockopt(3, SOL_SOCKET, SO_ERROR,
      [EHOSTUNREACH], [4])           = 0
```

| Where | Value | It says |
|---|---|---|
| result of `poll` (here `ppoll`) | 1 | the wait is over. `POLLOUT` is there although the call has failed |
| result of `getsockopt` | 0 | we could read the option |
| written into `result` | `EHOSTUNREACH` | the call has failed: "No route to host" |

If somebody listens at the other end, the third value is 0. Only then are you connected.

You don't have to write `finish_connect` yourself in the lab. It is given there, inside a function called `connect_socket`. You should know why it is there.

> **Common mistake:** Treating `EINTR` like every other error. The program runs for weeks. Then a harmless signal arrives, and it drops a good connection. Nobody can repeat the case, because nobody knows about the signal.

> **Coming from C#:** .NET hides `EINTR` from you, and repeats such calls inside its library. In C++ you *are* the library. That is why these three lines go into your own toolbox once, and into no program after that.

> **Pi 4B limit:** Your device will be stopped politely by a signal when it is updated or switched off, because on a Pi without a screen nobody presses a button for that. So signals are part of its normal life, and not a rare accident. Module 14 gives them lessons of their own.

> **On the bench:** Repeat the experiment with `patience`, against `nc -l 9000` on your laptop. Then use a much shorter pause between Ctrl-Z and `fg`. Does it make a difference to the result?

## Check yourself

1. `recv` returns -1 with `EINTR`. How many bytes have been lost?

<details><summary>Answer</summary>None. The call was cut short while it was waiting for the first byte. Whatever arrives lies ready for the next call.</details>

2. What is the difference between `EINTR` and `EAGAIN` for the program?

<details><summary>Answer</summary><code>EAGAIN</code> says that your time limit is over, and you decide what follows. <code>EINTR</code> says that somebody knocked, and the wait isn't over. You go on.</details>

3. `connect` returns -1 with `EINTR`, and a program makes a new socket and calls again. What is wasted?

<details><summary>Answer</summary>The first call goes on in the background, until the old socket is closed. The other side may see two visitors for a moment. It usually works, but it throws away a call that was about to succeed.</details>

## Recap

- A signal can cut a waiting call short: -1 and `EINTR`. Nothing is broken.
- Repeat `recv`, `send` and `poll`. After Ctrl-Z and `fg`, Linux repeats a `recv` for you only if the socket has no time limit.
- Don't repeat `connect`. The kernel is still calling: wait with `poll` for `POLLOUT`, and ask for `SO_ERROR`.

You can now listen with patience, and nothing throws you off. Talking looks easier. You call `send`, it returns a number, and you believe it. Do you?
