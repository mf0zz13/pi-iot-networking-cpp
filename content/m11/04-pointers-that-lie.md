# Pointers that lie: parsing a message from a stranger

**Where we are.** In lesson 3 you followed one pointer with your finger. In module 09 you learned the rule for hostile input: whatever arrives was perhaps made to hurt you, so check before you believe. A length field that lies was the example there. DNS adds a second kind of lie. A pointer lets the sender decide where your program reads next.

## A treasure hunt that never ends

You find a note: "Look under the flower pot." Under the pot: "Look in the letter box." In the letter box: "Look under the flower pot." A person laughs after the second round. A loop in a program goes on for ever, uses one whole processor core, and answers nobody.

Two bytes are enough: at offset 12, the bytes `c0 0c`. They say "the name at 12 continues at 12".

This is no theory. The mistake has been found again and again in real devices, and there is an RFC, number 9267, that does nothing but list such errors in DNS parsers. (An **RFC** is one of the numbered public documents that describe how the internet works. DNS itself is in RFC 1035.)

## First, honest pointers can chain

Pointers may be combined with labels, and one pointer may lead to a name that ends in another pointer. This is a genuine answer, for `mcclellan.cs.miami.edu`, from a teaching page of the University of Miami (Burton Rosenberg, 2009). We typed it in from the decoded fields and checked it against the UDP checksum of the recording. Part of its 106 bytes:

```text
 offset  bytes                       meaning
 12      09 mcclellan                label
 22      02 cs                       label
 25      05 miami                    label
 31      03 edu 00                   label, end
 ...
 68      05 davis  c0 16             "davis", then
                                     go to 22
 ...
 90      c0 44                       go to 68
```

`16` in hex is 22 and `44` in hex is 68. So the name at 90 reads: go to 68, `davis`, go to 22, `cs`, `miami`, `edu`, end. That is `davis.cs.miami.edu`, in two bytes.

Look at the direction of every arrow. 90 leads to 68, and 68 leads to 22. A server writes a message from front to back and can only point at something that it has already written. **Honest pointers go back.**

## The rule that ends every loop

We make that a condition. Note where the current piece of the name began. A pointer may only lead to a place **before** that. After the jump, the new piece begins at the target.

| Name starts at | Pointer to | Allowed? |
|---|---|---|
| 90 | 68 | yes, 68 < 90 |
| 68 (after the jump) | 22 | yes, 22 < 68 |
| 12 | 12 | no: itself |
| 40 | 60 | no: forward |

Why does this end every loop? The start gets smaller with every jump, and it cannot go below 0. After a limited number of jumps there is nowhere left to go. We do not have to count jumps, and there is no arbitrary limit that an honest message could exceed.

> **Common mistake:** Checking only whether a pointer leads to itself. Two pointers that lead to each other pass that check, and the program hangs all the same.

## The other lies

| Lie | What a careless program does | Our answer |
|---|---|---|
| pointer in a circle | hangs | every jump must go further back |
| pointer outside the message | reads foreign memory | `ByteReader` throws `ParseError` (both from module 04) |
| endless name through many labels | fills the memory | at most 255 bytes per name |
| top bits `01` or `10` | takes it for a label of 64 to 191 bytes | `ParseError` |
| "4000 answers follow" | reserves memory for 4000 | never reserve by the count, only loop |
| data length does not fit the data | reads the next record from the wrong place | compare what was used with the length |
| control characters in a name | disturb the terminal that shows the log | replace them by `?` |

The last line needs a word. A label can hold any byte, also `0x1B`, the start of the commands that change colours or clear a terminal. If you print a name from the network unchanged, a stranger controls your terminal. A dot **inside** a label is a trap as well: the single label `a.b` would look like two. So every byte that is not visible ASCII, and every dot inside a label, becomes `?`.

For all these cases the reaction is the same: throw `ParseError`, drop the message, go on. Nobody repairs a broken message.

> **Pi 4B limit:** The Pi 4B has four cores. A parser that hangs uses up one of them completely, and the chip gets warmer until it slows itself down at 80 °C. The LEDs freeze, too, because the program never gets back to them. Two bytes from outside would be enough to take a device off the network. The check costs one comparison.

## See it in C++

`demos/pointer_trace.cpp` trusts every pointer, so that you can watch what happens. Only an emergency brake stops it, after six jumps. It prints offsets and labels, and does not build a name.

```cpp
// Follows compression pointers through a message and shows every jump: first in a genuine
// answer, then in messages that were made to trap a careless program.
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"

// The answer for mcclellan.cs.miami.edu, from a page of the University of Miami (2009).
const nk::Bytes genuine = {
    0xab, 0xc9, 0x85, 0x80, 0x00, 0x01, 0x00, 0x01, 0x00, 0x02, 0x00, 0x01,              //  0 header
    0x09, 'm', 'c', 'c', 'l', 'e', 'l', 'l', 'a', 'n', 0x02, 'c', 's',                   // 12 question
    0x05, 'm', 'i', 'a', 'm', 'i', 0x03, 'e', 'd', 'u', 0x00, 0x00, 0x01, 0x00, 0x01,
    0xc0, 0x0c, 0x00, 0x01, 0x00, 0x01, 0x00, 0x00, 0x0e, 0x10, 0x00, 0x04,              // 40 answer
    0xac, 0x14, 0x00, 0x06,
    0xc0, 0x16, 0x00, 0x02, 0x00, 0x01, 0x00, 0x00, 0x0e, 0x10, 0x00, 0x08,              // 56 authority
    0x05, 'd', 'a', 'v', 'i', 's', 0xc0, 0x16,
    0xc0, 0x16, 0x00, 0x02, 0x00, 0x01, 0x00, 0x00, 0x0e, 0x10, 0x00, 0x02, 0xc0, 0x0c,  // 76 authority
    0xc0, 0x44, 0x00, 0x01, 0x00, 0x01, 0x00, 0x01, 0x51, 0x80, 0x00, 0x04,              // 90 additional
    0xac, 0x13, 0x00, 0x03};

// Trusts every pointer, except that it gives up after six jumps.
void trace(nk::ByteView message, std::size_t start) {
  std::cout << "name at " << start << ":";
  nk::ByteReader in(message);
  in.bytes(start);
  try {
    for (int jumps = 0; jumps < 6;) {
      const std::uint8_t length = in.u8();
      if (length == 0) {
        std::cout << " end\n";
        return;
      }
      if ((length & 0xC0) == 0xC0) {
        const std::size_t target = static_cast<std::size_t>(length & 0x3F) << 8 | in.u8();
        std::cout << " ->" << target;
        in = nk::ByteReader(message);
        in.bytes(target);
        ++jumps;
      } else {
        std::cout << " " << nk::to_text(in.bytes(length));
      }
    }
    std::cout << " ... still going\n";
  } catch (const nk::ParseError& error) {
    std::cout << " stopped: " << error.what() << "\n";
  }
}

int main() {
  std::cout << "genuine message, " << genuine.size() << " bytes\n";
  trace(genuine, 40);
  trace(genuine, 68);
  trace(genuine, 90);

  std::cout << "traps\n";
  trace(nk::Bytes{0xc0, 0x00}, 0);                                // points to itself
  trace(nk::Bytes{0xc0, 0x02, 0xc0, 0x00}, 0);                    // two that point at each other
  trace(nk::Bytes{0x03, 'h', 'a', '!', 0xc0, 0x00}, 0);           // grows with every round
  trace(nk::Bytes{0xc3, 0xff}, 0);                                // points outside the message
}
```

- `in = nk::ByteReader(message)` starts again at the front, and `in.bytes(target)` skips to the target. `ByteReader` can only go forward, so a jump back needs a fresh reader.
- `ByteReader` checks the end for us. That is why the last trap ends in a `ParseError` and not in foreign memory.
- `trace` throws its reader away afterwards. A real parser has one more duty: it must read the rest of the record afterwards. The type stands directly behind the two pointer bytes. It does not stand behind the final 0 that the jump led to; that 0 is somewhere in the front of the message. So you need two readers. One stays behind the first pointer, the other one jumps and reads the rest of the name.

```text
 ... c0 16 | 00 02 00 01 ...
          ^
          the main reader stays here

 22: 02 cs 05 miami 03 edu 00
     ^
     a second reader reads the rest of the name
```

## Run it

```text
pi@sentinel:~/course/code $ ./build/m11/pointer_trace
genuine message, 106 bytes
name at 40: ->12 mcclellan cs miami edu end
name at 68: davis ->22 cs miami edu end
name at 90: ->68 davis ->22 cs miami edu end
traps
name at 0: ->0 ->0 ->0 ->0 ->0 ->0 ... still going
name at 0: ->2 ->0 ->2 ->0 ->2 ->0 ... still going
name at 0: ha! ->0 ha! ->0 ha! ->0 ha! ->0 ha! ->0 ha! ->0 ... still going
name at 0: ->1023 stopped: message ends too early
```

The first trap jumps on the spot. The second runs between two places. The third is the meanest: it adds `ha!` in every round, so a program that collects the name also eats up the memory.

Now check the traps against the rule. 0 to 0: not further back, refused. 0 to 2: forward, refused. The third reads its label, then wants to go to 0, but this piece began at 0: refused. No trap survives the first jump.

> **On the bench:** Give a hanging program a try, on purpose. Change `jumps < 6` to `true` in a copy of the demo, build it, and run it with its output sent to `/dev/null`. In a second SSH window, run `cputemp` from module 01 every few seconds, or `vcgencmd measure_temp`, the Pi's own command for the same value. Stop it with Ctrl-C.

## Check yourself

1. The name at offset 50 is `02 pi c0 32`. Is that allowed? (0x32 is 50.)

<details><summary>Answer</summary>No. The piece began at 50, and the pointer leads to 50. The name would be pi.pi.pi… without an end.</details>

2. The header promises 65535 answers, but the message has 40 bytes. What should happen?

<details><summary>Answer</summary>The loop starts to read records and soon runs out of bytes. <code>ByteReader</code> throws <code>ParseError</code>. Nothing was reserved for 65535 records, so no harm is done.</details>

3. Why is a data length that is too **long** for a CNAME refused, although we could read the name anyway?

<details><summary>Answer</summary>Then the length and the content disagree, and we cannot know where the next record starts. A message that contradicts itself is not to be trusted.</details>

## Recap

- Pointers may chain, and in honest messages every one of them leads further back.
- "The target must be before the start of the current piece" ends every loop with one comparison.
- Counts, lengths and characters from the network are claims, not facts.

The message is now safe to read. One question is still open: did it come from the server that you asked?
