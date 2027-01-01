# The peer that left

**Where we are.** Your `send` loop from lesson 10 copes with a peer that is slow. Now the peer hangs up while you are still talking. That happens every day. Somebody closes a laptop. What Linux does to your program then is one of the nastiest defaults in network programming.

## Talking into a dead line

You talk on the phone, and the other one has hung up. Your next sentence still goes out into the line. Only then do you hear the tone.

It is often the same with TCP. Suppose the other program has read everything, and then ends. Your kernel gets the goodbye, but a goodbye only says "I won't send any more". So the next `send` still **succeeds**. Your kernel takes the bytes, as always, and sends them off. The other machine answers: "there is nobody here". Now your kernel knows, and a **later** `send` fails.

How many succeed before that? As many as you call before the answer is back. With a second between them it was one in our runs. Over a slow network it can be more. Don't build on a number.

How it fails is the trap. By default the kernel doesn't only return an error. It also sends your program a signal, `SIGPIPE`, and the default reaction to that signal is to end the program. No exception, no message, no destructors.

Who invented that? It was made for commands with `|` between them. In `cat huge.txt | head -1`, `head` leaves after one line, and `cat` should stop as well, quietly. For that it is exactly right. For a device it is a disaster: one closed laptop ends the whole program.

## The switch

`send` takes flags as its last argument. With `MSG_NOSIGNAL` there is no signal. The call only returns -1, and `errno` is `EPIPE`, "Broken pipe". That is an ordinary error, and you know how to treat those. The flag does nothing else. Any other error comes with it and without it.

```text
 peer has read everything, and ends
     |
 send ---> accepted (!)   ---> "nobody here"
     |
 a later send --+-- flags 0 ....... SIGPIPE: the end
                |
                +-- MSG_NOSIGNAL .. -1, EPIPE
```

## See it in C++

`demos/gone.cpp` sends a line each second, and you choose which kind of end you want:

```cpp
// Sends one line per second. End the other side, and see what a send to nobody does.
//   gone IP PORT signal|error
#include <sys/socket.h>

#include <chrono>
#include <exception>
#include <iostream>
#include <string>
#include <thread>

#include "call.hpp"

int main(int argc, char** argv) {
  const std::string mode = argc == 4 ? argv[3] : "";
  if (mode != "signal" && mode != "error") {
    std::cerr << "usage: gone IP PORT signal|error\n";
    return 2;
  }
  const int flags = mode == "error" ? MSG_NOSIGNAL : 0;
  try {
    const nk::UniqueFd fd = call(argv[1], argv[2]);
    for (int i = 1; i <= 30; ++i) {
      const std::string line = "line " + std::to_string(i) + "\n";
      if (::send(fd.get(), line.data(), line.size(), flags) < 0) nk::throw_errno("send");
      std::cout << "sent line " << i << std::endl;
      std::this_thread::sleep_for(std::chrono::seconds(1));
    }
  } catch (const std::exception& problem) {
    std::cout << problem.what() << "\n";
    std::cout << "still alive: we can clean up, and call again later\n";
    return 1;
  }
}
```

- The two modes differ in one number, `flags`. All the rest is the same.
- The `catch` block prints "still alive". Watch in which mode you see it.
- `std::endl` sends each line to the screen at once. If the program is ended by a signal, text that is still waiting inside it is lost.

## Run it

Window A: `nc -l 9000`. Window B, first **without** the flag. After the third line press Ctrl-C in window A:

```text
pi@sentinel:~/course/code $ ./build/m07/gone 127.0.0.1 9000 signal
sent line 1
sent line 2
sent line 3
sent line 4
pi@sentinel:~/course/code $ echo $?
141
```

The program is gone. The `catch` block has not run. The only trace is the exit code. When a signal has ended a program, the shell shows 128 plus the number of the signal: 141 − 128 = 13, and 13 is `SIGPIPE`. (That is a strong hint, and no proof. A program may also end with `return 141;`.)

Look at line 4, too. `nc` had already ended by then, and `send` reported success.

Now start `nc -l 9000` again, and do the same with the flag:

```text
pi@sentinel:~/course/code $ ./build/m07/gone 127.0.0.1 9000 error
sent line 1
sent line 2
sent line 3
sent line 4
send: Broken pipe
still alive: we can clean up, and call again later
```

## Three ways to leave

In both runs `nc` had read everything before it ended. That isn't always so. We tried three ways to leave, each time with `MSG_NOSIGNAL`:

| The other program | The next `send` | After that |
|---|---|---|
| has read everything, and ends | succeeds | `EPIPE` |
| ends, and leaves something unread | `ECONNRESET` | `EPIPE` |
| only stops sending, and goes on reading | succeeds, and the line arrives | the same again |

You know the second row from lesson 7. To see it here, start `nc -l 9000` and then `gone`, and press Ctrl-Z in window A after line 2. So `nc` has taken the call and read two lines. The kernel still accepts the next ones for `nc`, but `nc` doesn't read them. After line 4 we ended `nc` with `kill -9`. Look up its job number first, as in lesson 7:

```text
pi@sentinel:~/course/code $ ./build/m07/gone 127.0.0.1 9000 error
sent line 1
sent line 2
sent line 3
sent line 4
send: Connection reset by peer
still alive: we can clean up, and call again later
```

All four lines went out while `nc` was still there. With its end the line was cut at once, so not even one more `send` succeeded.

For the third row, start `nc -N -l 9000`, and press Ctrl-D while `gone` is running. With that `nc` says goodbye, and still prints one line after the other. A `recv` would return 0 now, and yet your lines arrive.

So the peer's goodbye doesn't tell you what the next `send` will do. Look at its result each time.

> **Common mistake:** "I catch all exceptions in `main`, so nothing can happen to me." A signal is no exception. No `catch` sees it. This one has its own switch, and you have to know about it. (`write` on a socket has no flags, and so no switch. Use `send`.)

> **Pi 4B limit:** A program that `SIGPIPE` has ended can't switch green off, and can't switch red on. What the pin does then depends on the kernel version (module 03). If it keeps its last state, green stays on: the device looks healthy and is dead. A program that got `EPIPE` is still there, and can switch green off and red on. In the tutorial you try both on your breadboard.

```visual
file: nobody-here.html
caption: The same hang-up twice, with one flag of difference. At which step do the two sides part?
text: Two runs stand side by side: on the left send gets the flags 0, on the right MSG_NOSIGNAL. Each side shows your program with the last result of send and a green and a red LED, below it the Pi's kernel, and at the bottom the laptop with nc. At the start both programs are running and green is on. nc has read everything up to line 3.
  Step 1: the laptop hangs up. Its goodbye, "that was all from me", reaches the Pi's kernel. The program doesn't look, because it only sends.
  Step 2: the program sends line 4. The kernel accepts it, and send reports a success, although nobody is there any more.
  Step 3: line 4 reaches the laptop, and the answer comes back: "nobody here". Now the kernel knows it. The program doesn't, and green is still on.
  Step 4: the program sends line 5. On the left the kernel answers with SIGPIPE. send never returns, and the program has ended with code 141. Nobody has switched green off, so it may still be on: the picture says "green on?". On the right send returns -1 with EPIPE. The program is still alive, switches green off and red on.
  Up to step 3 both sides are equal. The picture is a simulation of the first row of the table.
```

## All errors on one page

These are the values of `errno` that a client meets, and what they ask of you:

| `errno` | From | It means | Do |
|---|---|---|---|
| `ECONNREFUSED` | `connect` | turned away: usually nobody listens there | next address, or later |
| `EHOSTUNREACH`, `ENETUNREACH` | `connect` | no way there | next address, or later |
| `ETIMEDOUT` | mostly `connect` | no answer at all | next address, or later |
| `EAGAIN` | `recv`, `send` | your time limit is over | your decision |
| `EINTR` | `recv`, `send` | a signal came in between | the same call again |
| `EPIPE` | `send` | the peer is gone | close, call again later |
| `ECONNRESET` | `recv`, `send` | the peer has cut the line | close, call again later |

The last two mean the same for your program: this connection is over. Which one you get depends on details that you can't see from here. So handle both in the same way, and never only one of them.

> **On the bench:** Send to your laptop: `nc -l 9000` there, `./build/m07/gone LAPTOP-ADDRESS 9000 error` on the Pi. End it once with Ctrl-C, and once by cutting the laptop off: pull its cable, or switch off its Wi-Fi, whichever it uses. If you sit at this laptop with SSH, your windows freeze with it. Then let `gone` write into a file, as `patience` did in lesson 8, and read it afterwards. Which of the two does the Pi notice? (In our practice network `gone` sent all its 30 lines without a complaint after the cut. That is lesson 8 again, from the other side.)

## Check yourself

1. A program ends without a message, and `echo $?` says 141. What do you look for?

<details><summary>Answer</summary>Most likely signal 13, <code>SIGPIPE</code>, because 141 − 128 = 13. Look for a <code>send</code> without <code>MSG_NOSIGNAL</code>, or for a <code>write</code> on a socket.</details>

2. In our two runs one more `send` succeeded after `nc` had ended. Why?

<details><summary>Answer</summary>The kernel only takes the bytes into its buffer. It learns that nobody is there from the answer to them, and that comes later.</details>

3. The peer's goodbye had arrived long before you called `send`. Could the program have known?

<details><summary>Answer</summary>Yes, with a <code>recv</code>. It would have returned 0. A program that only sends never looks, and notices the end late. The tutorial makes use of that.</details>

## Recap

- After a hang-up a `send` can still succeed. How many do, and which error comes then, depends on how the peer left.
- `SIGPIPE` ends your program without a word. With `MSG_NOSIGNAL` you get the error `EPIPE` in its place.
- `EPIPE` and `ECONNRESET` both mean: this connection is over.

You have all the parts of a client that can be trusted. In the tutorial you put them on the breadboard. The Pi reports its temperature to your laptop, and three LEDs tell you how the conversation is going.
