# Lab: `nk/bytes.hpp`

## Goal

Write the header that every later protocol in this course stands on: a `ByteWriter` that builds messages, a `ByteReader` that never reads past the end, a sign extender for any width, and a hexdump. The program `lab_report` then uses your header to send the porch report, with a name in it.

## What you already have

Your file is `m04-bytes/lab/starter/include/nk/bytes.hpp`. These parts are finished:

| Given | What it does |
|---|---|
| `Bytes`, `ByteView` | short names: a vector of bytes, and a read-only span of bytes |
| `ParseError` | the exception for damaged data |
| `ByteWriter::u8`, `size`, `view`, `take` | append one byte; look at the result; `take` hands over the bytes and leaves the writer empty |
| `ByteReader::u8` … `u64` | each calls `number(size)`, which you write |
| `ByteReader::remaining`, `position` | how many bytes are left, and where we are |
| `as_bytes`, `to_text` | look at text as bytes; copy bytes into text |

`lab/starter/report.cpp` is complete too.

In each TODO, delete the `throw` line and the `(void)…` lines.

## Requirements

1. `u16(v)` appends two bytes, `u32(v)` four and `u64(v)` eight, the most significant byte first. Each returns the writer itself.
2. `bytes(v)` and `text(v)` append exactly the bytes they are given: no length in front, no zero at the end. Empty input appends nothing. Both return the writer itself.
3. `ByteReader::bytes(n)` returns a view of the next `n` bytes and moves the position past them. `bytes(0)` always works, also at the end, and returns an empty view.
4. If fewer than `n` bytes remain, `bytes(n)` throws `ParseError`, and the position stays where it was. This must hold for every `n`, including the largest `std::size_t`. The text of the exception is up to you.
5. `u8`, `u16`, `u32` and `u64` read big-endian. If the number is cut off, they throw `ParseError` and the position does not move.
6. `sign_extend(value, bits)` reads the lowest `bits` bits as two's complement and ignores all bits above them. It works for every width from 1 to 32. Any other width throws `std::invalid_argument`. Note that a one-bit number is either 0 or −1.
7. `hexdump(data)` returns one line for every 16 bytes, or an empty string if there is no data. The last line may be short, but its `|` stays in the same column. Every line ends with a newline, the last one too.

One line of the dump, exactly:

```text
0000  07 01 2c 8d ff 38 05 70  6f 72 63 68              |..,..8.porch|
```

| Part | Content |
|---|---|
| offset | position of the first byte, four lower-case hex digits, then two spaces |
| 16 cells | two lower-case hex digits and a space, or three spaces if there is no byte |
| gap | one extra space before cell 8 (counting from 0) |
| text | one space, `\|`, one character per byte, `\|`, newline |

A byte from `0x20` to `0x7E` is shown as its character, and every other byte as a dot. Beyond 65,535 bytes, show the lowest four digits of the offset (not tested).

## Suggested path

Run the tests after every TODO. Each test names its TODO. In this order, the last line of the test output goes from `0/13 passed` to 1, 2, 4, 6, 8, 10 and finally `13/13 passed`.

1. **On paper first.** Encode node 7, report 300, status `05`, −2.00 °C, name `porch` with its length in front.
2. **TODO 1 to 3**, the writer. The test for the chained calls passes after TODO 3.
3. **TODO 4**, `ByteReader::bytes`.
4. **TODO 5**, `number`. It calls `bytes(size)`.
5. **TODO 6**, `sign_extend`. Work out 4 bits on paper, then 12, then 32.
6. **TODO 7**, `hexdump`. Get the offset and the hex part right first. Then the gap, the empty cells and the text.

## Hints

<details><summary>TODO 1 and 2: how do I start?</summary>
Lesson 4 has both bytes of a 16-bit number: <code>v &gt;&gt; 8</code> and <code>v</code>. Give each to <code>u8()</code>, with a cast. For <code>u32</code>, think of the number as two 16-bit halves.
</details>

<details><summary>TODO 3: is there a loop-free way?</summary>
A loop with <code>push_back</code> is fine too. A vector can take a whole range: <code>data_.insert(data_.end(), v.begin(), v.end())</code>.
</details>

<details><summary>TODO 4: the test with the largest size_t fails</summary>
You are probably adding <code>n</code> to the position. The sum wraps round. Compare <code>n</code> with <code>remaining()</code>.
</details>

<details><summary>TODO 5: u8 to u32 work, but u64 gives a strange large number</summary>
You are shifting a single byte to its place, and the shift happens in <code>int</code>. Keep the running result in a <code>std::uint64_t</code>, shift <em>that</em> by 8, and add the next byte. Lesson 5 shows the idea with decimal digits.
</details>

<details><summary>TODO 6: a gentle hint</summary>
First cut off everything above the field with a mask. Then ask whether the top bit of the field is set. If it is, subtract 2 to the power of <code>bits</code>.
</details>

<details><summary>TODO 6: only 32 bits fail</summary>
<code>1u &lt;&lt; 32</code> is undefined, because the number has only 32 bits. Do the work in 64 bits: <code>std::int64_t{1} &lt;&lt; bits</code> is fine for every width here. Cast to <code>std::int32_t</code> at the end.
</details>

<details><summary>TODO 7: how do I get a hex digit without streams?</summary>
Keep the sixteen digits in a string, <code>"0123456789abcdef"</code>, and use the nibble as the index: <code>digits[b &gt;&gt; 4]</code> and <code>digits[b &amp; 0xF]</code>. The offset has four nibbles, at shifts 12, 8, 4 and 0.
</details>

<details><summary>TODO 7: a strong hint</summary>
Use two loops. The outer one runs over line starts: 0, 16, 32 and so on. The inner one <em>always</em> runs 16 times. For each cell, add the extra space if it is cell 8. Then add either three spaces or the byte. Collect the text column in a second string, and append it when the inner loop is done.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 04
pi@sentinel:~/course/code $ SAN=1 ./check.sh 04
```

The second command runs the same tests with the memory checkers on. You are done when both end like this:

```text
100% tests passed, 0 tests failed out of 1

Total Test time (real) =   0.01 sec
13/13 passed
```

`ctest` counts test programs, and there is one. The last line counts the checks inside it.

This is what you see if `u16` writes the low byte first:

```text
  FAIL  TODO 1: u16 writes the high byte first
        test_bytes.cpp:26: hex(ByteWriter().u16(0x012C).view()) was 2c 01, expected 01 2c
```

## On the bench

The program `lab_report` is `report.cpp` built with *your* header. It uses GPIO 17, 27 and 22 like the tutorial, and needs no `sudo`. (Without the breadboard, put `NK_SIM=1` in front of `./build/m04/lab_report`.) Build it, write a report into a file, and look at the file with a tool that has never heard of your header:

```text
pi@sentinel:~/course/code $ cmake -S m04-bytes -B build/m04
pi@sentinel:~/course/code $ cmake --build build/m04 -j2
pi@sentinel:~/course/code $ ./build/m04/lab_report encode 7 300 5 -200 porch > /tmp/report.bin
pi@sentinel:~/course/code $ od -A x -t x1z /tmp/report.bin
000000 07 01 2c 05 ff 38 05 70 6f 72 63 68              >..,..8.porch<
00000c
```

Compare that with your paper. Then decode it, and watch red and green:

```text
pi@sentinel:~/course/code $ ./build/m04/lab_report decode < /tmp/report.bin
0000  07 01 2c 05 ff 38 05 70  6f 72 63 68              |..,..8.porch|
node 7 (porch), report 300, lamps 5, -2.00 C
```

Last, cut the message off and see your `ParseError` at work. `head -c 9` passes on only the first 9 bytes:

```text
pi@sentinel:~/course/code $ head -c 9 /tmp/report.bin | ./build/m04/lab_report decode
0000  07 01 2c 05 ff 38 05 70  6f                       |..,..8.po|
bad report: message ends too early
```

The LEDs stay dark. If you chose your own text for the exception, you see that.

## Stretch goals

1. If you have a Linux PC, copy `/tmp/report.bin` to it and decode it there with `NK_SIM=1`.
2. Write a program that tries every possible cut: decode the first 0, 1, 2 … bytes of the report. Every short version must end in `ParseError`.
3. Add an alarm flag and a retry count to `report.cpp`, packed into the status byte as in lesson 2.
