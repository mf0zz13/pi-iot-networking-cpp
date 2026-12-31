# Whose problem is it?

**Where we are.** Your server calls in one visitor after the other (lesson 4), and they come from anywhere (lessons 5 and 6). So far all of them were polite. In this lesson one of them isn't, and your server falls over. The repair is short. The hard part is to decide *where* it belongs, and for that you ask a single question.

## A shop with one bad customer

A customer knocks over a display, shouts, and runs out without paying. What does the owner do? They sweep up and call "next, please". They don't close the shop for ever.

But if the *front door* has fallen off its hinges, calling "next, please" doesn't help. Then somebody has to repair the shop.

A server meets both kinds of trouble. For each error, ask: **whose problem is it?**

| What happened | Whose problem | What to do |
|---|---|---|
| a conversation breaks, falls silent, or brings nonsense | the visitor's | end this visit, take the next |
| `accept4`: `ECONNABORTED` | the visitor's: broken off on the bench | call `accept4` again |
| `accept4`: `EINTR` | nobody's: a signal came in between | call `accept4` again |
| `accept4`: `EMFILE` | yours: too many descriptors open | end, and say so |
| `bind`, `listen` | yours | end, and say so |
| `accept4`: anything else | we count it as yours | end, and say so |

`EINTR` you know from module 07, lesson 9. `ECONNABORTED` is new: "Software caused connection abort". A connection was broken off while it was waiting on the bench. (A visitor who sits there and hangs up politely is no error at all. You get the conversation as usual, and `recv` returns 0.)

The last row is a simplification. Other errors of `accept4` don't always mean that your door is broken. The manual, `man 2 accept`, names some network errors such as `EPROTO` that belong to the new connection, and advises you to try again after them, too. We keep to the two that you have a name for. If another one ever comes, the server ends with a clear message, and you know what to add.

## Where does the try go?

An exception goes up to the next `catch` that fits (module 02). So the *place* of the `try` decides who has to pay for an error:

```text
 try {                          <- the server's problems
   open the door
   while (true) {
     accept
     try {                      <- this visitor's problems
       talk
     } catch { note it }        -> next, please
   }
 } catch { say why, end }       -> the shop is closed
```

`accept` stands outside the inner `try`. If the door itself is broken, going round again doesn't help. `accept` would fail again at once, and again, thousands of times in a second, and each time you would write a line about it.

## See it in C++

`demos/whose_problem.cpp` sends back whatever it receives. You can start it with the inner `try` or without it:

```cpp
// Sends everything back, to one visitor after the other. What does a rude visitor do to it?
//   whose_problem PORT fragile|sturdy
#include <sys/socket.h>

#include <array>
#include <cerrno>
#include <exception>
#include <iostream>
#include <span>
#include <string>

#include "door.hpp"
#include "nk/tcp.hpp"

// Returns when the visitor hangs up. Throws if the conversation breaks.
void echo(int fd) {
  std::array<std::uint8_t, 512> buffer;
  while (const std::size_t count = nk::recv_some(fd, buffer)) {
    nk::send_all(fd, std::span(buffer).first(count));
  }
}

nk::UniqueFd next_visitor(int door) {
  while (true) {
    nk::UniqueFd visitor(::accept4(door, nullptr, nullptr, SOCK_CLOEXEC));   // who it is, nobody asks
    if (visitor) return visitor;
    // Neither of these two says anything about the door. All others we treat as our own problem.
    if (errno != EINTR && errno != ECONNABORTED) nk::throw_errno("accept");
  }
}

int main(int argc, char** argv) {
  const std::string mode = argc == 3 ? argv[2] : "";
  if (mode != "fragile" && mode != "sturdy") {
    std::cerr << "usage: whose_problem PORT fragile|sturdy\n";
    return 2;
  }
  try {
    const nk::UniqueFd door = open_door("127.0.0.1", argv[1]);
    std::cout << "open" << std::endl;
    for (int number = 1;; ++number) {
      const nk::UniqueFd visitor = next_visitor(door.get());   // outside the inner try
      if (mode == "fragile") {
        echo(visitor.get());
      } else {
        try {
          echo(visitor.get());
        } catch (const std::exception& problem) {   // the visitor's problem: this visit is over
          std::cout << "visitor " << number << " dropped: " << problem.what() << std::endl;
          continue;
        }
      }
      std::cout << "visitor " << number << " has finished" << std::endl;
    }
  } catch (const std::exception& problem) {   // our own problem: the server is over
    std::cerr << "whose_problem: " << problem.what() << "\n";
    return 1;
  }
}
```

- `echo` doesn't catch anything. It can't know what should happen after a failure, so it leaves that to its caller.
- `next_visitor` sorts the errors of `accept4`. After two of them it tries again. All the others are thrown, and there is no inner `try` around the call.
- The loop in `next_visitor` calls `accept4` with two `nullptr`. That is allowed, if you don't want to know who is calling.
- `continue` skips the line "has finished". The visitor is closed all the same, because the brace of the outer loop ends the life of `visitor` in any case.

## Run it

Now for the rude visitor. The shell `bash` can open a connection by itself, as descriptor 3. This one says something, never reads the answer, and leaves:

```text
bash -c 'exec 3<>/dev/tcp/127.0.0.1/5050; echo hi >&3; sleep 1'
```

You know from module 07, lesson 7, what its kernel does then. Unread bytes are left over, and so it doesn't say goodbye. It cuts the line. First the fragile server, in window A. In B come a polite visitor, the rude one, and another polite one:

```text
B: $ echo hello | nc -N 127.0.0.1 5050
   hello
B: $ bash -c 'exec 3<>/dev/tcp/127.0.0.1/5050; echo hi >&3; sleep 1'
B: $ echo hello | nc -N -v 127.0.0.1 5050
   nc: connect to 127.0.0.1 port 5050 (tcp) failed: Connection refused
```

```text
pi@sentinel:~/course/code $ ./build/m08/whose_problem 5050 fragile
open
visitor 1 has finished
whose_problem: recv: Connection reset by peer
```

One visitor has switched off the server for everybody. He didn't need a password for it, and perhaps he didn't even mean it. A laptop that is closed in the wrong moment does the same.

The same three visitors at the sturdy server:

```text
pi@sentinel:~/course/code $ ./build/m08/whose_problem 5050 sturdy
open
visitor 1 has finished
visitor 2 dropped: recv: Connection reset by peer
visitor 3 has finished
```

The third one got the `hello` back, and never found out about the second.

> **Common mistake:** One `try` around everything, in `main`, because "all exceptions are caught there". They are, and the server is over. The other way round is wrong as well: a `try` around `accept` *and* the visit. It survives everything, even a broken door, and then it fills your screen or your card with the same line for ever.

## Write it down, but not on the card

A dropped visitor deserves one line, with the reason. If something goes wrong every night at three, you want to know.

> **Pi 4B limit:** Strangers decide how many such lines there are. An SD card wears out from writing, so never let strangers write to your card. The servers of this course print to the terminal. In module 21 the system's log takes over, and it has an upper limit.

> **On the bench:** Leave `whose_problem 5050 sturdy` running in A. In B, connect with `nc -N 127.0.0.1 5050`, type a line, and end it with Ctrl-D. Then connect once more, type a line, and end this `nc` the hard way, as in module 07, lesson 7: press Ctrl-Z, run `jobs -l`, and look for the line with `nc -N 127.0.0.1 5050`. Then type `kill -9 %N`, with the number in brackets from that line in place of `N`. If there is no such line, kill nothing. Does the server call one of them "dropped", or both, or none? Predict it first, with the table from that lesson. At the end stop the server with Ctrl-C.

## Check yourself

1. The sensor's wire comes loose while a visitor is asking for the temperature, and `read()` throws. Whose problem is it?

<details><summary>Answer</summary>Not the visitor's, and not the server's door either. The best answer is a reply such as "sensor failed", and the conversation goes on. So this error wants a <code>try</code> of its own, even further inside. You write it in the lab.</details>

2. `accept4` fails with `EMFILE`. Why not wait a second and try again?

<details><summary>Answer</summary>A server with one visitor at a time needs four or five descriptors. If it has reached the limit, it has a leak, and that doesn't go away by waiting. It is better to end with a clear message. In module 21 something will be there that starts it again.</details>

3. In the sturdy server, what closes the conversation with visitor 2?

<details><summary>Answer</summary>The destructor of <code>visitor</code>, at the end of the round, also after a <code>continue</code>.</details>

## Recap

- Ask for each error whose problem it is. The place of the `try` is the answer in code.
- One `try` for each visit, inside the loop. `accept` stays outside.
- After `EINTR` and `ECONNABORTED` the server calls `accept4` again. All its other errors end our servers, and that is a simplification.

Your server survives its visitors now. Does it also survive its own restart? With `door.hpp` it does, and we still owe you the reason.
