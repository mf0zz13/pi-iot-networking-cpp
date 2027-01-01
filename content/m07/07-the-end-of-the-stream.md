# The end of the stream

**Where we are.** Lesson 6 showed that the tape has no marks. You can only tear off what is there. But all four experiments ended in the same way: `recv` returned 0. This is the only mark that TCP makes by itself. In this lesson you use it to collect everything that was sent, and you see what it doesn't promise.

## The last piece of tape

When the other side hangs up, its kernel sends a last note: "nothing more will come from me". You saw it in module 06, lesson 11, as the frame "that was all from me". It travels behind all the data, on the same tape. So you find it only after you have torn off everything else.

> **Key term — end of file, EOF:** `recv` returns 0. Everything that was sent has been read, and no more will follow. It is the same 0 that `read` gives at the end of a file.

A `recv` has three kinds of results, and each one asks for something else:

```text
 recv() returns
   |
   +-- > 0 ...  that many bytes. Go on.
   |
   +-- 0 .....  the end. Stop.
   |
   +-- -1 ....  an error. Look at errno.
```

The 0 stays. If you ask again, you get 0 again, at once, without waiting. A program that takes 0 for "nothing there yet" and asks again spins at full speed. On the Pi that costs one of the four cores, and it makes the processor hot.

There is one way to get a 0 that is no end: offer a buffer with room for 0 bytes. Then `recv` returns 0 because it could not bring more. So never call it with an empty buffer. Your library will refuse that.

## A message that ends with the call

Two programs can agree on this rule: the sender hangs up after its message, and not before. Then the 0 is the end mark of the message. The receiver collects everything until then, and it doesn't matter how the pieces were cut. But the 0 only tells you that the sender has stopped. Whether it kept to the rule, you can't see from it. Many simple services work like this. The price is one connection for each message.

## See it in C++

`demos/collect.cpp` sends a question, if you give it one, and collects the answer until the end. Its buffer has room for only 16 bytes. That is on purpose, because a correct program must not depend on it:

```cpp
// Collects everything that the other side says, until it has finished.
//   collect IP PORT [TEXT]     sends TEXT first, if there is one
#include <sys/socket.h>

#include <cerrno>
#include <cstring>
#include <exception>
#include <iostream>
#include <string>

#include "call.hpp"
#include "nk/bytes.hpp"

int main(int argc, char** argv) {
  if (argc != 3 && argc != 4) {
    std::cerr << "usage: collect IP PORT [TEXT]\n";
    return 2;
  }
  try {
    const nk::UniqueFd fd = call(argv[1], argv[2]);
    if (argc == 4) {
      const std::string question = argv[3] + std::string("\n");
      if (::send(fd.get(), question.data(), question.size(), 0) < 0) nk::throw_errno("send");
    }

    std::string all;
    nk::Bytes buffer(16);   // small on purpose: a message must not depend on it
    ssize_t received = 0;
    while ((received = ::recv(fd.get(), buffer.data(), buffer.size(), 0)) > 0) {
      all += nk::to_text(nk::ByteView(buffer).first(static_cast<std::size_t>(received)));
    }
    const int error = errno;   // means something only if received is -1
    if (received < 0) {
      std::cout << "cut off after " << all.size() << " bytes: " << std::strerror(error) << "\n";
      return 1;
    }
    std::cout << "the other side has finished, " << all.size() << " bytes:\n" << all;
    for (int again = 0; again < 3; ++again) {
      std::cout << "asked again: " << ::recv(fd.get(), buffer.data(), buffer.size(), 0) << "\n";
    }
  } catch (const std::exception& problem) {
    std::cerr << "collect: " << problem.what() << "\n";
    return 1;
  }
}
```

- The `while` does two things in one line: it calls `recv`, keeps the result, and goes on as long as it is above 0. This is a pattern that you will meet everywhere in network code.
- `all +=` puts the pieces together. How big they were is forgotten.
- After the loop, `received` is 0 or -1. With 0 you have every byte that the other side sent before its end. With -1 the line broke, and something may be missing. So the program has to look.
- The last loop asks three more times, to show that the 0 stays.

## Run it

Window A: `nc -N -l 9000`. Window B asks, and in window A you type two lines, and then Ctrl-D:

```text
$ ./build/m07/collect 127.0.0.1 9000 "how warm is it?"
the other side has finished, 45 bytes:
21.5 degrees in the hall
22.0 in the kitchen
asked again: 0
asked again: 0
asked again: 0
```

45 bytes with a buffer of 16. The seams have disappeared.

## Finished, or broken off?

Now the two cases that are less friendly. In the first one, start `nc -l 9000` again, call it without a question, type `21.5 degrees in the`, Enter, and then press **Ctrl-C**. The sender is killed in the middle of its sentence:

```text
pi@sentinel:~/course/code $ ./build/m07/collect 127.0.0.1 9000
the other side has finished, 20 bytes:
21.5 degrees in the
asked again: 0
asked again: 0
asked again: 0
```

The same 0. When a program ends, for whatever reason, its kernel closes the sockets for it and says the polite goodbye. So 0 means "nobody will send any more". It does **not** mean "the message was complete". If you need to know that, the message has to say how long it is. That is a reason for module 09.

In the second case the other side leaves without having read your question. In window A start `nc -l 9000`, and press Ctrl-Z to pause it. Then call it with a question from window B:

```text
$ ./build/m07/collect 127.0.0.1 9000 "how warm is it?"
```

It waits. Now you kill `nc` in window A. `kill -9` ends a program without asking it, and whatever it hasn't saved is lost. So look first which job is the right one. `jobs -l` lists everything that this window has paused or put into the background. This is a window in which something else was already running:

```text
$ jobs -l
[1]- 3208691 Running                 sleep 60 &
[2]+ 3208692 Stopped                 nc -l 9000
$ kill -9 %2
```

The number in brackets is the job's number, and `%2` means "job 2". **Take the number that stands beside `nc -l 9000` in your own list.** In a fresh window that is 1. If no line shows `nc -l 9000`, kill nothing, and begin again in a new window.

Window B now says:

```text
cut off after 0 bytes: Connection reset by peer
```

This time the kernel didn't say goodbye. It cut the line. Your `recv` returns -1, and `errno` is `ECONNRESET`. Each of two reasons is enough for that, and in this run you had both:

- **`nc` had never taken your call.** It was paused before you called, and only its kernel had answered. The kernel cuts such a call in any case, even if you have sent nothing. Taking a call is a step of its own, and you program it in module 08.
- **Your question was unread.** We tested that alone, with a program that had taken the call. It read one single byte of the question before it ended, and `collect` printed the very same line. (The "0 bytes" in it counts the answer, not the question.) When it had read the whole question, `collect` got its 0.

The error itself doesn't say how much was read. So after `ECONNRESET` the other program may have acted on a part of what you sent, or on none of it.

Is `kill -9` to blame, because it is so rough? No. We repeated both tests with the signal of Ctrl-C, and `collect` printed the same lines. (Ctrl-C itself doesn't reach a paused program. For `nc` we typed `kill -INT %2` and then `fg`, because the signal works only when `nc` wakes up.) **How a program is ended makes no difference here. Once it has taken your call, what counts is whether it leaves something unread.**

| The other program | Your `recv` | Say to yourself |
|---|---|---|
| hangs up after its last byte | 0 | the end |
| is killed in mid-sentence, and has read everything | 0 | the end, perhaps too early |
| ends, and has left something unread, or has never taken your call | -1, `ECONNRESET` | broken off |
| loses its power or its cable | *waits* | lesson 8 |

The last row is the hardest one. Even if the whole message had arrived before the cable came out, your program would go on waiting. Nobody has told it that this was the end.

```visual
file: four-endings.html
caption: Choose an ending. Cover the laptop with your hand: which endings can the program tell apart?
text: At the top is the laptop with two fields: what nc is doing, and whether its message is complete. Below it is the cable, and below that everything that the program on the Pi can know: how many bytes it has collected, what recv does, and what the program says. You choose one of four endings, with two steps each.
  Hangs up, step 1: the whole message arrives, two lines with 45 bytes. The program can't know yet whether more will come, so it waits in recv.
  Step 2: nc ends, and its kernel sends "nothing more will come from me". recv returns 0, and the program says "the other side has finished, 45 bytes".
  Killed, step 1: only "21.5 degrees in the" arrives, 20 bytes.
  Step 2: Ctrl-C ends nc in the middle of the sentence. Its kernel sends the same goodbye, recv returns the same 0, and the program says "the other side has finished, 20 bytes". Only the laptop's side shows that half is missing.
  Killed with unread bytes, step 1: the Pi's question "how warm is it?" lies in the laptop's kernel, and nc has not read it.
  Step 2: nc is killed. Its kernel cuts the line, recv returns -1 with ECONNRESET, and the program says "cut off after 0 bytes".
  Cable out, step 1: the whole message arrives, 45 bytes, as with the first ending.
  Step 2: the cable comes out. Nothing travels any more, no goodbye and no error. nc is still running, the message is complete, and recv waits.
  So 0 means that nobody will send any more, and it says nothing about whether the message was complete. The picture is a simulation. The numbers of bytes are the ones from our runs above.
```

> **Common mistake:** `if (received <= 0) break;` and then using the data. An error and a proper end look the same afterwards. Half a configuration file gets stored as if it were a whole one.

> **Pi 4B limit:** Memory is limited, and `collect` keeps everything that the other side sends. Someone who never hangs up can fill your Pi. Between two programs of your own, that is fine for now. In module 09 every message gets a largest size.

> **On the bench:** Let your laptop be the sender: `echo "red on" | nc -N -l 9000` there, and `./build/m07/collect LAPTOP-ADDRESS 9000` on the Pi. (On macOS, leave out `-N`. If `nc` doesn't end by itself, press Ctrl-C.) Then make the laptop send a whole text file, with `nc -N -l 9000 < FILE`. Does the number of bytes agree with `ls -l FILE`?
>
> On Windows, or without a laptop, do both in two SSH windows, because PowerShell can't send a file with `<`. Type the laptop's commands in window A, and take `m07-tcp-clients/CMakeLists.txt` as the file. In window B, call `127.0.0.1`.

## Check yourself

1. `recv` returns 0. May you call `send` on this socket?

<details><summary>Answer</summary>You may. The 0 says only that the other side sends nothing more. It may still be listening, or it may be gone completely. The 0 doesn't tell you which. Lesson 11 shows what a <code>send</code> to nobody does.</details>

2. A program uses the processor to 100 % after the other side has hung up. What do you look for?

<details><summary>Answer</summary>A loop around <code>recv</code> that doesn't stop at 0. It gets 0 again and again, without any waiting.</details>

3. You receive a file until the 0, and it is shorter than the original. No call has reported an error. How can that be?

<details><summary>Answer</summary>The sending program ended early, for example because of a fault or Ctrl-C. Its kernel closed the connection properly. Only a length or an end mark in the data could have told you.</details>

## Recap

- `recv` returns 0 at the end of the stream, behind all the data, and from then on always.
- Collect until 0, and you have every byte that was sent before the end, however it was cut.
- 0 means "no more". It doesn't mean "complete". `ECONNRESET` means "cut off". When a program that has taken your call ends, its unread bytes decide which of the two you get, and not the way it was ended.

The table has one row in which nothing happens. The cable is out, and your program waits. How long?
