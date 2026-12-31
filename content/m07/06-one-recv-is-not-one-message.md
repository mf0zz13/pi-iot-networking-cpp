# One recv is not one message

**Where we are.** In lessons 1 to 5 you got a connection to anybody who has a name, and sent something through it. Now you receive. In module 01 `read` was allowed to return less than you asked for, and with a file that hardly ever mattered. With `recv` it always matters. Nearly everybody gets this wrong at first, and the wrong program works fine on the first day.

So don't believe this lesson. Run it. There are four experiments. **Write down your prediction before each one.**

## The question

The other side sends two commands, `led=on` and `led=off`, with two calls of `send`. You call `recv`. What do you get?

- (a) one command with each `recv`
- (b) something else

Most people say (a). It feels like letters: two go into the box, and two come out. Keep that picture in mind, and see how long it survives.

## The tool

`recv(fd, buffer, size, flags)` copies bytes that have arrived into your buffer, and returns how many it was. `demos/chunks.cpp` prints the result of every single call:

```cpp
// Prints what each single recv() returns.
//   chunks IP PORT [WAIT_MS] [BUFFER_SIZE]
// WAIT_MS: sleep this long after connecting, before the first recv (default 0).
// BUFFER_SIZE: the most that one recv may bring (default 4096).
#include <sys/socket.h>

#include <chrono>
#include <exception>
#include <iostream>
#include <thread>   // std::this_thread::sleep_for

#include "call.hpp"
#include "nk/bytes.hpp"

void show_every_recv(int fd, std::size_t buffer_size) {
  nk::Bytes buffer(buffer_size);
  std::size_t total = 0;
  for (int number = 1;; ++number) {
    const ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
    if (received < 0) nk::throw_errno("recv");
    std::cout << "recv #" << number << ": " << received << " bytes\n";
    if (received == 0) break;   // the other side has finished: lesson 7
    const auto count = static_cast<std::size_t>(received);
    total += count;
    // Only the first `count` bytes are new. What lies behind them is old.
    if (count <= 32) std::cout << nk::hexdump(nk::ByteView(buffer).first(count));
  }
  std::cout << "total: " << total << " bytes\n";
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: chunks IP PORT [WAIT_MS] [BUFFER_SIZE]\n";
    return 2;
  }
  try {
    const int wait_ms = argc > 3 ? parse_number(argv[3], 0, 60'000) : 0;
    const int buffer_size = argc > 4 ? parse_number(argv[4], 1, 1'000'000) : 4096;
    const nk::UniqueFd fd = call(argv[1], argv[2]);
    std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
    show_every_recv(fd.get(), static_cast<std::size_t>(buffer_size));
  } catch (const std::exception& problem) {
    std::cerr << "chunks: " << problem.what() << "\n";
    return 1;
  }
}
```

- `nk::ByteView(buffer).first(count)` takes only what this call has brought. A `Bytes` has no `first`, so we make a view of it first. The buffer is used again and again, and behind the new bytes lie old ones.
- 0 bytes means that the other side has finished. Lesson 7 is about that.
- `WAIT_MS` and `BUFFER_SIZE` are the two knobs that we turn now.

In every experiment window A is the sender, with `nc -N -l 9000`. `nc` sends a line whenever you press Enter. Ctrl-D means "end of my input", and `-N` makes `nc` hang up then.

## Experiment 1: two lines, one second apart

Window B: `./build/m07/chunks 127.0.0.1 9000`. In window A type `led=on`, Enter, wait a second, `led=off`, Enter, Ctrl-D:

```text
recv #1: 7 bytes
0000  6c 65 64 3d 6f 6e 0a                              |led=on.|
recv #2: 8 bytes
0000  6c 65 64 3d 6f 66 66 0a                           |led=off.|
recv #3: 0 bytes
total: 15 bytes
```

One command with each `recv`. So it is (a), it seems. This is the moment at which many people stop testing.

## Experiment 2: the same lines, but we are busy

Now our program waits for ten seconds before its first `recv`, like a program that has something else to do: `./build/m07/chunks 127.0.0.1 9000 10000`. Type the same two lines and Ctrl-D within these ten seconds. **Your prediction?**

```text
recv #1: 15 bytes
0000  6c 65 64 3d 6f 6e 0a 6c  65 64 3d 6f 66 66 0a     |led=on.led=off.|
recv #2: 0 bytes
total: 15 bytes
```

Both commands in one `recv`. Did `nc` really send twice? Watch it, with `strace -e trace=write nc -N -l 9000` in window A:

```text
write(4, "led=on\n", 7)                 = 7
write(4, "led=off\n", 8)                = 8
```

Two calls there, one result here. The sender did the same as in experiment 1. Only **our** timing was different.

## Experiment 3: a small buffer

The same typing again. This time we offer room for only 5 bytes: `./build/m07/chunks 127.0.0.1 9000 0 5`

```text
recv #1: 5 bytes
0000  6c 65 64 3d 6f                                    |led=o|
recv #2: 2 bytes
0000  6e 0a                                             |n.|
recv #3: 5 bytes
0000  6c 65 64 3d 6f                                    |led=o|
recv #4: 3 bytes
0000  66 66 0a                                          |ff.|
recv #5: 0 bytes
total: 15 bytes
```

Compare #1 and #3. Both say `led=o`. A program that acts on what one `recv` brings can't tell *on* from *off*.

## Experiment 4: a lot of data

"Then I take a big buffer," you may say. Window A sends 200,000 bytes at once, and we offer room for 100,000:

```text
A: head -c 200000 /dev/zero | nc -N -l 9000
B: ./build/m07/chunks 127.0.0.1 9000 0 100000
```

We ran this pair five times on a Pi 4B and changed nothing in between. Three of the runs:

| Run | Calls with data | Sizes |
|---|---|---|
| 1 | 12 | 16384, 32768, nine times 16384, 3392 |
| 3 | 11 | 16384, 32768, eight times 16384, 19776 |
| 5 | 4 | 16384, 32768, 70144, 80704 |

The same programs, the same data, the same machine, and three different results. Yours will be different again. Only one number was the same every time: 200,000 in total.

## What is going on

Forget the letters. TCP is a **paper tape** that comes out of a slot in the wall. Far away somebody types on it. You tear off as much as has come out when you happen to look. There is no mark on the tape where the writer paused.

```text
 send("led=on\n")   send("led=off\n")
        \                /
 the tape:   l e d = o n \n l e d = o f f \n

 exp. 1     |----- 7 -----|------ 8 -------|
 exp. 2     |------------- 15 -------------|
 exp. 3     |--- 5 ---|-2-|--- 5 ---|- 3 --|
             each recv() tears off a piece:
             the numbers are its bytes
```

Put experiments 2 and 3 together, a late start *and* a small buffer, and `recv` brings 5, 5 and 5 bytes. The second piece is `n`, the newline, and `led`: the end of one command and the beginning of the next.

```visual
file: paper-tape.html
caption: You are the timing. Press recv before each send, then after both. Then offer room for only 5.
text: Above are two buttons for the laptop, send("led=on\n") with 7 bytes and send("led=off\n") with 8 bytes. In the middle lies the tape in the Pi's kernel, with one cell for each of the 15 bytes. Below are the pieces that your program gets, each with the number of its recv and its number of bytes. You decide when to send, when to call recv, and whether there is room for 4096 bytes or for 5. The room is offered with the call, so you can't change it while a recv waits.
  Every recv takes from the front of the tape what is there, but no more than there is room for. If the tape is empty, the recv waits, and the next send ends the wait at once.
  Call recv before each send, with room for 4096: 7 and 8 bytes, one line for each recv, as in experiment 1.
  Send both lines first, then call recv: 15 bytes in one piece, as in experiment 2.
  Room for 5, recv before the send, and again until the tape is empty: 5, 2, 5 and 3 bytes, as in experiment 3. The first and the third piece both say led=o.
  Both lines first, and room for 5: 5, 5 and 5 bytes. The second piece holds bytes of both sends.
  The tape never shows where a send ended. Only the total is the same each time, 15 bytes. The picture is a simulation of these experiments.
```

> **Key term — byte stream:** TCP delivers all bytes, in order, each of them once. It does not deliver where one `send` ended and the next one began. It doesn't even know.

The calls on both sides don't belong together. The kernel over there collects bytes and cuts them into segments as it likes. The kernel here collects what arrives, and `recv` takes from that:

| Situation | `recv` |
|---|---|
| something is there | returns at once, with what is there, at most your buffer size |
| nothing is there | waits for at least one byte |
| the other side has finished, and you have read everything | returns 0 |

> **Common mistake:** Believing experiment 1. On your desk, with short lines and pauses, one `send` very often looks like one `recv`. Then the device moves to a place with busy Wi-Fi. Two commands arrive together, and the second one is lost. Nobody has changed a line of code.

> **Coming from C#:** `NetworkStream.Read` behaves exactly like `recv`. If you have never met this problem, you probably used `StreamReader.ReadLine`. It collects until a line is complete. In C++ you write this collector yourself, in module 09.

So how do you receive a message? TCP leaves the marks to you. Either you put them into the stream, such as a newline or a length in front. That is module 09. Or the sender hangs up when the message is complete, and you collect until then. That is the next lesson. Until module 09, one rule is enough: **never treat what one `recv` brings as one message.**

> **Pi 4B limit:** A slow or busy Pi is experiment 2 all day long. While your program reads the sensor or writes to the card, bytes keep arriving and pile up. A program that is right only when it is quick enough is wrong on a small computer.

> **On the bench:** Imagine that `led=on` and `led=off` switch your green LED, and that the program compares each `recv` with `"led=on\n"`. What does it do in experiment 3? Nothing at all, and there is no error message. In the tutorial the laptop can talk to your Pi, and you will see why we show those bytes and don't obey them.

## Check yourself

1. The other side calls `send` three times, with 100 bytes each. You call `recv` once, with a buffer of 4096. What can you get?

<details><summary>Answer</summary>Any number from 1 to 300. Often it will be 100, 200 or 300, but nobody promises that. The rest comes with later calls.</details>

2. Your buffer has room for 1024 bytes, and `recv` returns 40. Has the sender finished?

<details><summary>Answer</summary>You can't know. 40 bytes were there at that moment. Only 0 says that nothing more will come.</details>

3. In experiment 2, how could the program find out where `led=on` ends?

<details><summary>Answer</summary>From the bytes themselves: there is a newline between the two commands. TCP doesn't tell, but the sender has put a mark into the stream.</details>

## Recap

- TCP is a stream. It keeps the bytes and their order, and forgets where a `send` ended.
- What one `recv` brings depends on timing, on the size of your buffer, and on luck.
- Only the total is certain.

Every experiment ended with a `recv` that brought 0 bytes. That zero is worth a closer look, because it says less than you think.
