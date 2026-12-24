# TCP is a byte stream: four experiments

**Where we are.** In lessons 1 and 2 you connected and sent one greeting. Now you receive. In module 01 you learned that `read()` may return less than you asked for. `recv()` has the same habit, and on a network it matters much more. Almost every beginner gets this wrong, and the wrong program works fine on the first day.

So this lesson does not ask you to believe anything. You run four experiments. **Write down your prediction before each one.**

## The question

The other side sends two commands, `led=on` and then `led=off`, with two separate calls. You call `recv()`. What do you get?

- (a) one command per `recv`
- (b) something else

Most people say (a). It feels like sending two letters: two go in, two come out. Keep that picture in mind and see how long it survives.

## The tool: a program that hides nothing

`recv(fd, buffer, size, flags)` copies bytes that have arrived into your buffer and returns how many there were. `m07-tcp-clients/demos/chunks.cpp` prints the result of every single call:

```cpp
// Prints exactly what each recv() returns. This is the experiment program of the module.
//   chunks IP PORT [WAIT_MS] [BUFFER_SIZE]
// WAIT_MS: sleep this long after connecting, before the first recv (default 0).
// BUFFER_SIZE: the most that one recv may return (default 4096).
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <chrono>
#include <iostream>
#include <string>
#include <thread>  // only for std::this_thread::sleep_for

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

// Lesson 1, packed into a function.
nk::UniqueFd connect_to(const std::string& ip, int port) {
  sockaddr_in peer{};
  peer.sin_family = AF_INET;
  peer.sin_port = htons(static_cast<std::uint16_t>(port));
  peer.sin_addr.s_addr = htonl(nk::Ipv4Addr::parse(ip).value().value);
  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  if (::connect(fd.get(), reinterpret_cast<const sockaddr*>(&peer), sizeof peer) != 0) {
    nk::throw_errno("connect");
  }
  return fd;
}

void show_every_recv(int fd, std::size_t buffer_size) {
  nk::Bytes buffer(buffer_size);
  std::size_t total = 0;
  for (int number = 1;; ++number) {
    const ssize_t received = ::recv(fd, buffer.data(), buffer.size(), 0);
    if (received < 0) nk::throw_errno("recv");
    if (received == 0) {
      std::cout << "recv #" << number << ": 0 bytes, the other side has finished\n";
      std::cout << "total: " << total << " bytes\n";
      return;
    }
    const auto count = static_cast<std::size_t>(received);
    total += count;
    std::cout << "recv #" << number << ": " << count << " bytes\n";
    // Only the first `count` bytes are new. The rest of the buffer is old or empty.
    if (count <= 32) std::cout << nk::hexdump(nk::ByteView(buffer).first(count));
  }
}

int main(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: chunks IP PORT [WAIT_MS] [BUFFER_SIZE]\n";
    return 2;
  }
  try {
    const int wait_ms = argc > 3 ? std::stoi(argv[3]) : 0;
    const std::size_t buffer_size = argc > 4 ? std::stoul(argv[4]) : 4096;
    const nk::UniqueFd fd = connect_to(argv[1], std::stoi(argv[2]));
    std::this_thread::sleep_for(std::chrono::milliseconds(wait_ms));
    show_every_recv(fd.get(), buffer_size);
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `connect_to` is lesson 1 packed into a function. `.value()` on the `optional` throws if the text is not an IPv4 address.
- `recv` has three kinds of result: more than 0 is a number of bytes, 0 is the end, -1 is an error.
- `first(count)` takes only the bytes that this call delivered. The buffer is reused, so behind them you would find old data.
- `WAIT_MS` and `BUFFER_SIZE` are the two knobs that we turn in the experiments.

Compile it:

```text
pi@sentinel:~/course/code $ g++ -std=c++20 -Wall -Wextra -Inetkit/include \
    m07-tcp-clients/demos/chunks.cpp -o /tmp/chunks
```

In every experiment, terminal A is the sender. `nc` sends each line when you press Enter. Ctrl-D means "end of my input", and `-N` tells `nc` to pass that on by ending the connection.

## Experiment 1: two lines, a second apart

Terminal A: `nc -N -l 5000`. Terminal B: `/tmp/chunks 127.0.0.1 5000`. In A type `led=on`, Enter, wait a second, `led=off`, Enter, Ctrl-D. Terminal B shows:

```text
recv #1: 7 bytes
0000  6c 65 64 3d 6f 6e 0a                              |led=on.|
recv #2: 8 bytes
0000  6c 65 64 3d 6f 66 66 0a                           |led=off.|
recv #3: 0 bytes, the other side has finished
total: 15 bytes
```

Answer (a), it seems. One command per `recv`. This is the moment where many people stop testing.

## Experiment 2: the same lines, but we are busy

Same typing in terminal A. In B, the program now waits ten seconds before its first `recv`, like a program that is busy with something else:

`/tmp/chunks 127.0.0.1 5000 10000`

Type both lines and Ctrl-D within the ten seconds. **Your prediction?**

```text
recv #1: 15 bytes
0000  6c 65 64 3d 6f 6e 0a 6c  65 64 3d 6f 66 66 0a     |led=on.led=off.|
recv #2: 0 bytes, the other side has finished
total: 15 bytes
```

Two sends, one `recv`. Was it really two sends? `strace` can watch `nc` do it. Start terminal A with `strace -e trace=write nc -N -l 5000` and repeat:

```text
write(4, "led=on\n", 7)                 = 7
write(4, "led=off\n", 8)                = 8
```

Two calls on one side, one result on the other. The sender did nothing different from experiment 1. Only *our timing* changed.

## Experiment 3: a small buffer

Same typing again. Our program now offers only 5 bytes of space: `/tmp/chunks 127.0.0.1 5000 0 5`

```text
recv #1: 5 bytes
0000  6c 65 64 3d 6f                                    |led=o|
recv #2: 2 bytes
0000  6e 0a                                             |n.|
recv #3: 5 bytes
0000  6c 65 64 3d 6f                                    |led=o|
recv #4: 3 bytes
0000  66 66 0a                                          |ff.|
recv #5: 0 bytes, the other side has finished
total: 15 bytes
```

Look at #1 and #3. Both say `led=o`. A program that acted on one `recv` at a time could not tell *on* from *off*.

## Experiment 4: more data, three identical runs

"Fine," you may say, "I'll use a big buffer." Terminal A sends 200,000 bytes in one go, and we offer room for 100,000. Run this pair three times without changing anything:

```text
A: head -c 200000 /dev/zero | nc -N -l 5000
B: /tmp/chunks 127.0.0.1 5000 0 100000
```

Three real runs on one machine:

| Run | Calls that returned data | Sizes |
|---|---|---|
| 1 | 8 | 16384, 32768, then five times 16384, 68928 |
| 2 | 11 | nine times 16384, 32768, 19776 |
| 3 | 2 | 100000, 100000 |

Same programs, same data, same machine, three different results. Your numbers will be different again. The total is 200,000 every time. That is the only thing you can count on.

## What is going on

Forget the letters. TCP is a **paper tape** that comes out of a slot in the wall. The sender types on it at the far end. You tear off as much as has come out when you happen to look. The tape has no marks where the sender paused.

```text
 sender:   send("led=on\n")   send("led=off\n")
                 \                 /
 the stream:   l e d = o n \n l e d = o f f \n
               |-------------|---------------|  exp. 1
               |-----------------------------|  exp. 2
               |---------|---|---------|-----|  exp. 3
 receiver:     each recv() tears off what is there
```

> **Key term — byte stream:** TCP delivers the bytes complete, in order and without duplicates. It does not deliver, or even know, where one `send` ended and the next began.

The two sides are not connected call to call. The sender's kernel collects bytes and cuts them into packets as it sees fit. Our kernel collects arriving packets in a buffer. `recv` empties that buffer, up to the size we offer. The precise rules of `recv`:

| Situation | `recv` returns |
|---|---|
| data is waiting | at once: what is there, at most your buffer size |
| nothing is waiting | it waits until at least 1 byte arrives |
| the other side has finished and everything has been read | 0 |

The 0 is called end of file, or **EOF**, as with a file. It comes after the last byte, never before. And it stays: every further `recv` returns 0 again. A program that ignores it spins at full speed on one of the Pi's four cores.

> **Common mistake:** Believing in experiment 1. On your desk, with small messages and pauses, one `send` very often looks like one `recv`. Then the device goes to a busy Wi-Fi, two commands arrive together, and the second one is lost. Nothing in the code changed.

> **Coming from C#:** `NetworkStream.Read` behaves exactly like `recv`. If you have never seen this problem, you probably used `StreamReader.ReadLine`, which collects bytes until a line is complete. In C++ you write that collector yourself, in module 09.

## So how do you receive a message?

TCP leaves the marks to you. With today's tools there is one safe way: the sender closes the connection when it is done, and you collect everything until `recv` returns 0. Many simple services work like that, and so does the test in your lab.

For a conversation with many messages you need marks inside the stream, such as a newline or a length in front. Module 09 builds that. Until then, follow one rule: **never treat the result of one `recv` as one message.**

> **On the bench:** Picture `led=on` and `led=off` as commands for your green LED. After experiment 3, what would a program do that compared each `recv` with `"led=on\n"`? Nothing at all, and without any error message.

## Check yourself

1. The other side calls `send` three times with 100 bytes each. You call `recv` once with a buffer of 4096. Which results are possible?

<details><summary>Answer</summary>Any number from 1 to 300. Often 100, 200 or 300, but nothing guarantees it. The remaining bytes come with later calls.</details>

2. `recv` returned 40, with a buffer of 1024 bytes. Does that mean the sender has finished?

<details><summary>Answer</summary>No. It means that 40 bytes were there at that moment. Only a return value of 0 means the sender has finished.</details>

3. Which promise does TCP make about the bytes themselves?

<details><summary>Answer</summary>They arrive in the order they were sent, without gaps and without duplicates. If that becomes impossible, you get an error, not wrong data.</details>

## Recap

- TCP carries a stream of bytes. It keeps the order and forgets the boundaries between sends.
- What one `recv` returns depends on timing, buffer size and luck. Only the total is certain.
- 0 means the other side has finished.

There is one case we skipped. The table says that `recv` waits when nothing is there. For how long? Next you find out why "for ever" is the answer, and how to change it.
