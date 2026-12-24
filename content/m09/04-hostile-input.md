# Half frames and lying lengths

**Where we are.** In lesson 2 you saw the shape of a streaming decoder, and in lesson 3 the SNP header. Put together, they give a decoder for frames. Two questions are open: what to do when only a part has arrived, and what to do when the header lies.

## A stranger with a form

Imagine a clerk who fills in orders from strangers. A form says: "Please reserve 4 billion shelves; the goods will follow." A bad clerk starts clearing shelves. A good clerk looks at the number, knows what this shop can hold, and hands the form back.

Your decoder is that clerk. The length field is an order from somebody you do not know.

> **Key term — hostile input:** data that arrives from outside and does not follow the rules, whether by attack, by a bug or by accident. A program on a network must stay safe with any input, not only with the input its own partner sends.

## The order of the decisions

When you look at the bytes that are waiting, there are four possible situations:

```text
      waiting bytes
           |
   fewer than 8? ------- yes --> nullopt: need more
           | no
   magic, version, type,
   length allowed? ----- no ---> ParseError: hang up
           | yes
   whole payload here? - no ---> nullopt: need more
           | yes
   return the frame and
   move past 8 + length
```

Three points in this order matter.

**Waiting is not an error, and an error is not waiting.** Half a header is normal, so the answer is `nullopt`, and not a single byte may be removed: the next `feed` completes it. A wrong header never becomes right, however long you wait, so the answer is an exception.

**Fewer than 8 bytes are not judged at all.** Suppose 6 bytes wait and already begin with `GE`. We could refuse now. Our decoder says `nullopt` and refuses with the eighth byte. That costs two more bytes of waiting, and it buys one simple rule: a header is either incomplete or checked as a whole. A peer that never sends the eighth byte is a matter of time, not of memory; we come to that below.

**Judge the header before waiting for the payload.** The header is complete after 8 bytes. If the length is 4 billion, those 8 bytes are all you will ever need to say no. If you first wait for the payload, you store what the stranger sends, and the check comes too late.

## What a length can do

A u32 can hold numbers up to 4,294,967,295. As a length, that is 4 GiB. A receiver that reserves the memory at once is in trouble after 8 bytes:

```cpp
// What a length field can do to a receiver that believes it.
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

// How much of the Pi's memory this program uses right now, in KiB.
long memory_in_use() {
  std::ifstream status("/proc/self/status");
  std::string word;
  long kib = 0;
  while (status >> word) {
    if (word == "VmRSS:") {
      status >> kib;
      break;
    }
  }
  return kib;
}

// Skips magic, version and type; this demo is about the last field of the header.
std::uint32_t announced_length(nk::ByteView header) {
  nk::ByteReader reader(header);
  reader.bytes(4);
  return reader.u32();
}

nk::Bytes trusting_receiver(nk::ByteView header) {
  return nk::Bytes(announced_length(header));   // make room for the payload to come
}

nk::Bytes careful_receiver(nk::ByteView header) {
  const std::uint32_t length = announced_length(header);
  if (length > 65536) throw nk::ParseError("payload too large");
  return nk::Bytes(length);
}

int main() {
  // Eight bytes from a stranger. The length field says 0x04000000 = 64 MiB.
  const nk::Bytes hostile{0x4E, 0x4B, 1, 3, 0x04, 0x00, 0x00, 0x00};

  const long before = memory_in_use();
  {
    const nk::Bytes room = trusting_receiver(hostile);
    std::cout << "trusting: " << hostile.size() << " bytes received, memory grew by "
              << (memory_in_use() - before) / 1024 << " MiB\n";
  }
  try {
    careful_receiver(hostile);
  } catch (const nk::ParseError& problem) {
    std::cout << "careful:  " << hostile.size() << " bytes received, refused: "
              << problem.what() << "\n";
  }
}
```

- `memory_in_use()` reads what the kernel says about our own process. `VmRSS` is the memory that is really in use, in KiB.
- `trusting_receiver` creates a vector with the announced size. `std::vector` fills it with zeros, and writing the zeros makes the kernel provide real memory.
- `careful_receiver` compares first. The number 65536 is the limit in SNP.
- We ask for 64 MiB and not for 4 GiB on purpose. The demo should not bring down your Pi.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/trusting_receiver
trusting: 8 bytes received, memory grew by 64 MiB
careful:  8 bytes received, refused: payload too large
```

Eight bytes from a stranger moved 64 MiB of your memory. That is a factor of eight million.

A receiver that does not reserve but collects bytes as they come is slower to kill, but not safe. The Pi 4B has gigabit Ethernet. At full speed, 4 GiB arrive in about 35 seconds.

## Why the limit is 65536

> **Pi 4B limit:** The smallest Pi 4B has 1 GB of memory and many have 2 GB. There is no "add more", and the operating system, your sensor code and your logs live in the same memory.

What happens when it runs out? First the system becomes slow, because Linux tries to free memory everywhere, and may move data to the microSD card, which is slow and wears out. Then the kernel ends a process to save the rest. It usually picks one that uses a lot, which is your program. The LEDs stay as they are, the readings stop, and nobody is there to restart it.

Now the same attack against a decoder with a limit:

| | No limit | SNP limit |
|---|---|---|
| Largest payload a header can order | 4 GiB | 64 KiB |
| Memory the decoder needs for one client, roughly | all of it | under 200 KiB |
| 50 such clients | all of it | under 10 MB |
| Largest frame we send ourselves today | 31 bytes | 31 bytes |

Why under 200 KiB and not 64? Add it up:

- The decoder may hold one unfinished frame: 64 KiB.
- A growing vector often reserves twice what it needs: another 64 KiB.
- The finished payload is copied into the `Frame`: another 64 KiB.

That makes 192 KiB, plus a little for headers and the last receive. Three times the limit, not once. A rough upper bound is what you want here. You can multiply it by the number of clients and compare it with the board.

The limit has a price: nobody can send a file of 1 MB in one frame. They have to cut it into several. For a device that sends 31 bytes every two seconds, 64 KiB is generous. Choose limits this way: far above what honest peers need, far below what the machine can bear.

> **Common mistake:** Checking the size with `8 + length > waiting` in 32-bit arithmetic. With a length of `0xFFFFFFFC`, the sum wraps around to 4, and the check says that everything is here. Compare the length itself with the limit first, and then with `reader.remaining()`. No addition, no overflow.

## Memory is not the only resource

A peer can also take your **time**. It connects and says nothing. Or it sends seven bytes of a header and stops. The decoder is right to say "need more", but your server from module 08 serves one client at a time, and everybody else waits.

So a server needs limits outside the decoder, too. You know the tool from module 07: a timeout. The node in the lab hangs up if a client has not introduced itself after five seconds, and if a client does not accept data for five seconds.

## After an error, hang up

Could the decoder skip the bad bytes and look for the next `4e 4b`? No. After a wrong header nobody knows where the next frame starts. The two bytes may occur inside a payload, and an attacker could put a false frame exactly there.

So `ParseError` from a frame decoder means one thing: close this connection. Our decoder makes that hard to overlook. The bad header stays at the front, so every further call of `next()` throws again. An honest client can connect again and starts with a clean stream. Your **server** keeps running; only this one conversation ends.

## Do not move the table for every frame

One detail about speed. In lesson 2, `next()` erased each record from the front of the buffer. Erasing at the front moves everything behind it. Suppose 1000 telemetry frames of 31 bytes wait together: 31 KB. Erasing them one at a time moves about 15 MB in total.

The course's decoder remembers how far it has read instead:

```text
 buffer_  [ frame 1 | frame 2 | frame 3 | half a fr ]
                              ^
                              consumed_
          handed out already  | still waiting
```

`next()` only moves `consumed_` forward and erases nothing. The bytes of a finished frame stay in the buffer until the next `feed()`. That call erases the finished part once, sets `consumed_` back to 0, and then appends the new data. The result is the same, and the bytes move once per receive.

For the same reason, `next()` returns a copy of the payload and not a `ByteView` into the buffer. The next `feed` moves the buffer, and a view would then point at something else.

## Check yourself

1. The decoder has these bytes: `4e 4b 01 09 00 00`. What does `next()` do, and what after two more bytes `00 64`?

<details><summary>Answer</summary>First nullopt: only 6 of 8 header bytes are here. Then ParseError: type 9 does not exist. It does not matter that the 100 payload bytes are missing.</details>

2. A header is correct and has length 5, and 4 payload bytes are here. Which bytes may the decoder remove now?

<details><summary>Answer</summary>None. It returns nullopt and leaves everything as it is. If it removed the header, it would read the payload as a header next time.</details>

3. Someone raises the limit to 16 MiB "to be safe". What would you ask?

<details><summary>Answer</summary>Which message needs it, and how many clients can connect at once. Ten clients could then hold 160 MiB and more, for a device whose own frames have 31 bytes.</details>

## Recap

- An incomplete frame means "wait and change nothing". A wrong header means "hang up".
- Judge every header field as soon as the header is complete, before any memory is spent on the payload.
- A limit turns "all of the Pi's memory" into a number you can calculate.

Frames now survive the network. What is missing is an agreement about who says what, and when: the protocol itself.
