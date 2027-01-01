# Accepted is not delivered

**Where we are.** Since lesson 1 you have called `send`, and have done nothing with its result but print it. That was careless. This lesson shows what the number means, how more than half of your data can vanish without an error, and the loop that prevents it.

## The counter at the post office

You bring five parcels to the counter. The clerk puts them on the shelf behind and gives you a receipt. It says "we have them". It doesn't say "your friend has opened them".

And if the shelf is nearly full? Then the clerk takes three, and pushes two back to you. If you leave with your receipt and don't look, two parcels stay behind on the counter.

`send` is that counter. It copies your bytes into a buffer in the kernel, and returns **how many** it has copied. The kernel delivers them later, while your program is already doing something else.

```text
 your program     the Pi's kernel      the other kernel
 +--------+ send  +-------------+      +--------------+
 |  data  |-----> | send buffer | ===> | recv buffer  |
 +--------+       +-------------+  ^   +--------------+
              ^                    |          |
              |                 network       v
      send() returns here              the other program
```

> **Key term — partial send:** a `send` that took fewer bytes than you offered. It is no error. The rest is still your job.

If the other program doesn't read, its buffer fills up. Then your kernel may not send any more, and your own buffer fills up as well. From then on `send` waits for room.

When does a partial send happen? On a socket like ours, `send` normally waits until it could take everything. It comes back early if something ends that wait: a time limit, or a signal. In module 13 you meet sockets that never wait, and there it happens all the time. The remedy is always the same, so we write it once, and right.

## See it in C++

`demos/big_send.cpp` offers 8 MiB to somebody who doesn't read:

```cpp
// Sends 8 MiB, and shows how much each send() really accepted.
//   big_send IP PORT
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
#include <exception>
#include <iostream>

#include "call.hpp"
#include "nk/bytes.hpp"

void send_and_show(int fd, nk::ByteView rest) {
  for (int number = 1; !rest.empty(); ++number) {
    const ssize_t sent = ::send(fd, rest.data(), rest.size(), MSG_NOSIGNAL);
    const int error = errno;
    std::cout << "send #" << number << ": offered " << rest.size() << ", ";
    if (sent >= 0) {
      std::cout << "accepted " << sent << std::endl;
      rest = rest.subspan(static_cast<std::size_t>(sent));   // step over what was accepted
    } else if (error == EAGAIN) {
      std::cout << "no room for 2 seconds, trying again" << std::endl;
    } else if (error == EINTR) {
      std::cout << "interrupted, trying again" << std::endl;   // lesson 9: nothing was accepted
    } else {
      errno = error;
      nk::throw_errno("send");
    }
  }
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: big_send IP PORT\n";
    return 2;
  }
  try {
    const nk::UniqueFd fd = call(argv[1], argv[2]);
    const timeval two_seconds{2, 0};   // lesson 8, for the other direction
    if (::setsockopt(fd.get(), SOL_SOCKET, SO_SNDTIMEO, &two_seconds, sizeof two_seconds) != 0) {
      nk::throw_errno("SO_SNDTIMEO");
    }
    const nk::Bytes data(8 * 1024 * 1024, 'x');
    send_and_show(fd.get(), data);
    std::cout << "the kernel has accepted all " << data.size() << " bytes\n";
  } catch (const std::exception& problem) {
    std::cerr << "big_send: " << problem.what() << "\n";
    return 1;
  }
}
```

- `rest` is a view of the bytes that the kernel has not taken yet. Making it shorter costs nothing, because a view copies nothing.
- `rest = rest.subspan(sent)` steps over what was taken. The next `send` begins where the last one stopped.
- The loop ends when `rest` is empty. It doesn't end because one `send` has succeeded.
- After `EINTR` it calls again, as in lesson 9. Nothing was accepted, so `rest` stays as it is.
- After `EAGAIN` it calls again, too, but for another reason. A knock at the door is no reason to stop. A time limit that is over may well be one, and somebody has to decide that. This demo decides to go on, to show you what happens. In the lab the caller decides.
- `MSG_NOSIGNAL` is the subject of lesson 11.

## Run it

Your call shall get through, but `nc` shall not read. So start it in window A, and pause it at once with Ctrl-Z. `wc -c` will count what arrives in the end:

```text
$ nc -l 9000 | wc -c
^Z
[1]+  Stopped                 nc -l 9000 | wc -c
```

A paused program can be called all the same, because it is the kernel that answers. Window B:

```text
pi@sentinel:~/course/code $ ./build/m07/big_send 127.0.0.1 9000
send #1: offered 8388608, accepted 2633835
send #2: offered 5754773, accepted 95232
send #3: offered 5659541, no room for 2 seconds, trying again
```

There it is. The first `send` took less than a third, and reported success. Watch the clock, too. Each of these three calls took two seconds. The first two filled the room there was, waited for more until the time was over, and then returned **what they had**. You get -1 and `EAGAIN` only if not a single byte could be taken.

Now type `fg` in window A. `nc` wakes up and reads:

```text
send #4: offered 5659541, accepted 5659541
the kernel has accepted all 8388608 bytes
```

Window A prints `8388608`. Nothing is missing. Without the loop, two thirds of the data would be gone, and nobody would have told you.

Do it once more. Start the same line in window A again, and don't press Ctrl-Z this time:

```text
pi@sentinel:~/course/code $ ./build/m07/big_send 127.0.0.1 9000
send #1: offered 8388608, accepted 8388608
the kernel has accepted all 8388608 bytes
```

`nc` read so quickly that there was always new room before the two seconds were over. So one `send` was enough, even for 8 MiB. That is why a missing loop survives so many tests.

It is no rule. The other side has to read, and it has to read **fast** enough. We tried a listener with a small buffer that took 16 KB every 10 ms, from beginning to end:

```text
send #1: offered 8388608, accepted 5578752
send #2: offered 2809856, accepted 2809856
the kernel has accepted all 8388608 bytes
```

Nobody was paused, and yet the first `send` left a third of the data behind.

```visual
file: ten-parcels.html
caption: Ten parcels, and room for three in each kernel. How many does send report, and how many has somebody read by then?
text: Four rows stand below each other: your program with ten parcels, the send buffer in the Pi's kernel, the recv buffer in the other kernel, and the other program. Each buffer has three places. Fields show the number of the send, how many parcels it offered, and how many were accepted. You choose whether the other program is paused or reads.
  Paused, step 1: send #1 offers all ten. Parcels 1 to 3 go into the send buffer, and send waits.
  Step 2: they travel on into the recv buffer, and 4 to 6 take their places. Nobody reads, so both buffers are full.
  Step 3: the time limit is over, and send returns 6. Four parcels are still in your program, and the other program has read none.
  Step 4: send #2 offers the four. Not one finds room, so it returns -1 with EAGAIN.
  Step 5: the other program wakes up and reads 1 to 3. That makes room: 4 to 6 move into the recv buffer, and send #3 brings 7 to 9 into the send buffer.
  Step 6: 10 follows, and send #3 returns 4. Your program has nothing left, but only six parcels have been read.
  Step 7: the last four arrive. Without the loop, 7 to 10 would never have been sent.
  Reads, steps 1 and 2: the same beginning. 1 to 3 lie in the recv buffer, 4 to 6 in the send buffer, and send #1 waits.
  Step 3 is the first difference: the other program takes 1 to 3. So 4 to 6 move into the recv buffer, and 7 to 9 into the send buffer. Only 10 is still in your program, and send #1 still waits.
  Step 4: the other program takes 4 to 6. So 7 to 9 move into the recv buffer, 10 finds room in the send buffer, and send #1 returns 10. At this moment six parcels have been read. Step 5: the last four arrive. One send was enough, because the other program made room before the time limit was over.
  So "accepted" comes first, and "delivered" comes later. Your program sees only the first. The picture is a simulation with round numbers. Real buffers are measured in bytes.
```

## Giving up in the middle

Suppose you set a limit of two seconds, and your loop gives up after half a message. Then that half is in the stream already. Nothing takes it back. If you now send the whole message again on the same connection, the other side reads half a message, and then a complete one, without a mark in between.

So there is a rule: **after a failed send, close the connection, and begin again on a new one.**

> **Common mistake:** Reading the result of `send` as "they've got it". It means "my kernel has got it". If you have to know that a reading has arrived, the other program has to say so, in a message of its own.

> **Pi 4B limit:** What lies between "accepted" and "delivered" is in the Pi's memory. In our run that was over 2 MB. If somebody pulls the plug now, all of it is gone, although each `send` had reported success. For a reading that must not get lost, the device waits for an answer before it forgets it. You build that in modules 17 and 20.

> **On the bench:** Repeat the experiment with `nc` on your laptop, over the real network. The number that the first `send` accepts will be different, because two kernels and a network take part in it. On Linux and macOS, Ctrl-Z works there as well. On Windows, leave this one out: PowerShell has neither `wc` nor this Ctrl-Z.

## Check yourself

1. You offer 1000 bytes, and `send` returns 600. What do you call next?

<details><summary>Answer</summary><code>send</code>, from byte 600 on, with a size of 400. If you offered all 1000 again, the first 600 would be in the stream twice.</details>

2. `send` has returned 20 for a message of 20 bytes. Where can these bytes be now?

<details><summary>Answer</summary>In the Pi's send buffer, on their way, in the other kernel's buffer, or in the other program. You only know that they have left yours.</details>

3. Send #1 waited for two seconds and then reported success. Why not `EAGAIN`?

<details><summary>Answer</summary>It had taken 2,633,835 bytes. If it had returned -1, you couldn't know about them, and you would send them twice. So a call that has taken something reports how much.</details>

## Recap

- `send` hands bytes to the kernel, and perhaps not all of them. Go on until nothing is left.
- Accepted means "in my kernel". It doesn't mean "arrived", and still less "read".
- After giving up in the middle of a message, start again on a new connection.

In this lesson the other side was slow. In the next one it is gone, and `send` answers that in a way that ends your program without a word.
