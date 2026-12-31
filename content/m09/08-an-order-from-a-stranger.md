# An order from a stranger

**Where we are.** The header says how many bytes follow, and so far you have believed it (lessons 6 and 7). But that number comes from somebody you don't know. In lesson 4 a sender needed 32 MiB of letters to fill 32 MiB of your memory. With a length field, eight bytes are enough.

## A form with a large number

Somebody hands in a form at a warehouse: "Please reserve four billion shelves. The goods will follow." A bad clerk starts to clear shelves. A good one looks at the number, knows what fits into this warehouse, and hands the form back.

> **Key term — hostile input:** data from outside that doesn't keep to the rules, whether by attack, by mistake or by accident. A program on a network must stay safe with **every** input, and not only with what its own partner sends.

How large can the lie be? The length is a u32, so up to 4,294,967,295. That is 4 GiB. Your Pi may not even have that much.

## See it in C++

`demos/trusting_receiver.cpp` has two receivers, and gives both the same header:

```cpp
// What a length field can do to a receiver that believes it.
#include <cstdint>
#include <iostream>

#include "memory.hpp"
#include "nk/bytes.hpp"

constexpr std::uint32_t max_payload = 65536;

// Skips magic, version and type. This demo is about the last field of the header.
std::uint32_t announced_length(nk::ByteView header) {
  nk::ByteReader reader(header);
  reader.bytes(4);
  return reader.u32();
}

nk::Bytes trusting_receiver(nk::ByteView header) {
  return nk::Bytes(announced_length(header));   // make room for the payload that will come
}

nk::Bytes careful_receiver(nk::ByteView header) {
  const std::uint32_t length = announced_length(header);
  if (length > max_payload) throw nk::ParseError("payload too large");
  return nk::Bytes(length);
}

int main() {
  // Eight bytes from a stranger. The length field says 0x04000000, and that is 64 MiB.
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

- `nk::Bytes(length)` makes a vector of this size and fills it with zeros. Writing the zeros makes the kernel hand out real memory.
- `careful_receiver` compares first, and only then does it make room. The two lines are the whole difference.
- We ask for 64 MiB, and not for 4 GiB. The demo shouldn't bring your Pi down.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/trusting_receiver
trusting: 8 bytes received, memory grew by 64 MiB
careful:  8 bytes received, refused: payload too large
```

Eight bytes from a stranger have moved 64 MiB of your memory. That is a lever of one to eight million.

"Then I don't reserve anything, and collect the bytes as they come." That is slower to kill, but no safer: the sender only has to send. The Pi 4B has gigabit Ethernet, and at full speed 4 GiB arrive in less than a minute.

## The number of SNP

So SNP has a limit: a payload has at most **65,536 bytes**, that is 64 KiB. Whoever announces more is refused, on the strength of the header alone.

What does a client cost you now? Begin with the bytes. The program in the lab receives at most 2048 bytes at a time, and takes every finished frame off the table before it receives again. So at most one unfinished frame is waiting there, 65,543 bytes, and one new piece comes on top: **67,591 bytes**.

The memory is more than that, because a vector doesn't grow byte by byte. When its block is full, it asks for a new one, here twice as large. It copies everything, and only then gives the old block back. For a moment it has both. We wrote down every block that the lab's decoder asked for, while a frame of the largest size came in pieces of 2048 bytes:

| Moment | Blocks | Together |
|---|---|---|
| 64 KiB are full, and the last 8 bytes don't fit (the header needs room, too) | 64 + 128 KiB | 192 KiB |
| the frame is complete, and its payload is handed out as a copy | 128 + 64 KiB | **192 KiB** |

That is a measurement, and no promise. Cut in a different way, the same frame took a few bytes more. Another library may let its vectors grow differently. And when we laid four such frames on the table with *one* `feed`, it was 320 KiB. `feed` stores whatever it is given. Only the 2048 bytes of the program keep that small. What the kernel keeps for the connection isn't counted at all.

But now there *is* a number, and you can calculate with a number. Reckon with 200 KiB for each client, and fifty of them cost 10 MB. Without the limit, one client costs everything.

The limit has a price. A file of 1 MB doesn't fit into one frame, so somebody has to cut it into pieces. Our largest frame so far has 31 bytes. Choose limits like that: far above what honest partners need, and far below what the machine can bear.

## A rule for both sides

A limit in the protocol binds the sender as well. What should your own program do if it is about to send 65,537 bytes?

It could send them. Then the partner's decoder refuses the frame and hangs up, and you look for the mistake over there. It is better to stop **before** sending, and with a different exception:

| Who made the mistake | Exception | Where it leads you |
|---|---|---|
| somebody outside sent us nonsense | `ParseError` | end this conversation |
| our own program wants the impossible | `std::length_error`, from `<stdexcept>` | repair our program |

`std::length_error` belongs to the family of `std::invalid_argument` from module 04: "this call was wrong". Whoever reads the log at night sees by the name of the exception whether to look outside or inside.

> **Common mistake:** Adding first and comparing afterwards: `if (8 + length > waiting)`. With 32 bits and a length of `0xfffffffc`, the sum is 4, and the check says that everything has arrived. You know that from module 04, lesson 10. Compare the length by itself with the limit, and then with what is left. Nothing is added, so nothing can wrap round.

> **Common mistake:** Making the limit larger "to be on the safe side". It is the other way round. Every client may use up what you allow.

> **Pi 4B limit:** The smallest Pi 4B has 1 GB of memory, and you can't add any. When it runs out, Linux first gets slow, because it looks for free memory everywhere, and then it ends a program, usually the largest one. A limit is how you decide in advance that this won't happen.

> **On the bench:** Look at how much your Pi has: `free -m`. Take the column `available`, and work out how many clients at 200 KiB fit into it. Then think about who could connect that often.

## Check yourself

1. Somebody raises the limit to 16 MiB. What do you ask?

<details><summary>Answer</summary>Which message needs that, and how many clients may be connected at once. Reckon as in the table, with three times the limit: ten of them could then hold about 480 MiB, for a device whose own frames have 31 bytes.</details>

2. A header is correct, the length is 65,536, and no payload comes. Is that an attack?

<details><summary>Answer</summary>You can't tell, and you needn't. The frame is allowed, so the decoder waits. What it costs in memory is limited. Whether anybody ends the waiting is a question for the program around it. A limit on silence would (module 08, lesson 11). The node of the lab has a clock for the Hello only. After that, a hub may be quiet for as long as it likes, also in the middle of a frame (lesson 12).</details>

3. Your program calls `encode_frame` with a payload that is too large, and catches the exception as if it came from a client. What happens?

<details><summary>Answer</summary>It hangs up on a client who has done nothing wrong, and the log blames the client. The mistake in your own program stays.</details>

## Recap

- A length from outside is an order from a stranger. Compare it with a limit before you make room for that many bytes, or wait for them. The bytes that have really arrived are stored in any case.
- A limit turns "all of the memory" into a number that you can calculate with. Count the copies, too.
- Too much from outside is a `ParseError`. Too much from ourselves is a `std::length_error`.

You know now what has to be checked. What is still open is *when*, because the bytes come one after the other.
