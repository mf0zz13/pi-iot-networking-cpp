# Lab: `nk/bytes.hpp`, a reader and a writer

## Goal

Write the header that every later protocol of the course stands on: a `ByteWriter` that builds messages, a `ByteReader` that never reads past the end, a sign extender for any width, and a hexdump. The program `lab_report` then uses your header to send the porch report, with a name in it.

## What you already have

- From lessons 3 and 7: shifts, and big-endian from the first byte to the last.
- From lessons 4 and 5: widen before you shift, and the rule for the sign bit.
- From lessons 9 and 10: the sixteen digits, the printable bytes, and the one check that is right.
- The starter, in `m04-bytes/lab/starter`:

| File | What to do |
|---|---|
| `include/nk/bytes.hpp` | TODO 1 to 7 |
| `report.cpp` | nothing; a program that uses your header |
| `lamps.hpp` | nothing; the class `Lamps` from the tutorial, which `report.cpp` uses |

These parts of the header are done:

| Given | What it does |
|---|---|
| `Bytes`, `ByteView` | short names: a vector of bytes, and a read-only span of bytes |
| `ParseError` | the exception for damaged data, as in lesson 10 |
| `ByteWriter::u8`, `size`, `view`, `take` | append one byte; look at the result; `take` hands the bytes over and leaves the writer empty |
| `ByteReader::u8` to `u64` | each calls `number(size)`, which you write |
| `ByteReader::remaining`, `position` | how many bytes are left, and where the finger is |
| `as_bytes`, `to_text` | look at a text as bytes; copy bytes into a text |

All commands start in `~/course/code`:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ nano m04-bytes/lab/starter/include/nk/bytes.hpp
```

Please leave `netkit/include/nk/bytes.hpp` closed until you are finished. It is the solution.

**One thing in the code is new.** The functions of the writer return `ByteWriter&`, and end with `return *this;`. `*this` is the object whose function is running, so each call gives the writer back, and the next call can follow at once:

```cpp
w.u8(7).u16(300).u8(0x8D);   // the same as w.u8(7); w.u16(300); w.u8(0x8D);
```

This is called **chaining**. The code then reads like the description of the format.

## Requirements

1. `u16(v)` appends two bytes, `u32(v)` four and `u64(v)` eight, the most significant one first. Each returns the writer itself.
2. `bytes(v)` and `text(v)` append exactly what they are given: no length in front, no zero at the end. Empty input appends nothing. Both return the writer itself. One thing is the caller's duty: `v` must not look at the writer's own bytes. So `w.bytes(w.view())` is not allowed. While the vector grows, it may move its bytes, and the view would look at memory that is gone (module 02). Whoever needs that makes a copy first. You don't have to check for it.
3. `ByteReader::bytes(n)` returns a view of the next `n` bytes and moves the position past them. A field that ends exactly at the end of the data is fine. `bytes(0)` always works, also at the end, and returns an empty view.
4. If fewer than `n` bytes are left, `bytes(n)` throws a `ParseError`, and the position stays where it was. That holds for every `n`, also for the largest number that fits into a `std::size_t`. You choose the text of the exception.
5. `u8`, `u16`, `u32` and `u64` read big-endian. If the number is cut off, they throw a `ParseError`, and the position doesn't move.
6. `sign_extend(value, bits)` reads the lowest `bits` bits as a signed number and ignores all bits above them. It works for each width from 1 to 32. Any other width throws a `std::invalid_argument`.
7. `hexdump(data)` returns one line for each 16 bytes, and an empty string if there is no data. The last line may be short, but its text column begins at the same place. Each line ends with a newline, the last one too.

One line of the dump, exactly:

```text
0000  07 01 2c 8d ff 38 05 70  6f 72 63 68              |..,..8.porch|
```

| Part | Content |
|---|---|
| offset | position of the line's first byte, four lower-case hex digits, then two spaces |
| 16 cells | each one: two lower-case hex digits and a space, or three spaces if there is no byte |
| gap | one extra space before cell 8, counted from 0 |
| text | one space, `\|`, one character per byte, `\|`, newline |

Bytes from `0x20` to `0x7E` appear as their character, all others as a dot. Beyond 65,535 bytes, show the lowest four digits of the offset. (That is not tested.)

## Suggested path

Start on paper. Write down the bytes of this message: node 7, report 300, status `05`, −2.00 °C, name `porch` with its length in front. You will meet them again below.

| After | Function | Tests passed |
|---|---|---|
| the start | – | 0/13 |
| TODO 1 | `ByteWriter::u16` | 1/13 |
| TODO 2 | `u32` and `u64` | 2/13 |
| TODO 3 | `bytes` and `text` | 4/13 |
| TODO 4 | `ByteReader::bytes` | 6/13 |
| TODO 5 | `number` | 8/13 |
| TODO 6 | `sign_extend` | 10/13 |
| TODO 7 | `hexdump` | 13/13 |

Run `./check.sh 04` after each one. It prints two counts. The first is the one in the table. The second is about the given program, built with your header: it begins at 2/6, and reaches 6/6 with TODO 7. Look at the first until then.

When you fill in a function, delete its `throw` and the `(void)` lines. A `(void)name;` only stops the compiler from complaining about an unused name.

If `check.sh` ends with `BUILD FAILED`, no test has run yet. Read the first error: it names a file and a line, and that is nearly always the function you changed last.

## Hints

<details><summary>TODO 1 and 2: how do I start?</summary>
Lesson 7 has both bytes of a 16-bit number: <code>v &gt;&gt; 8</code> and <code>v</code>. Give each to <code>u8()</code>, with a cast. For <code>u32</code>, think of the number as two halves of 16 bits.
</details>

<details><summary>TODO 3: how do I append many bytes?</summary>
A loop with <code>push_back</code> is fine. A vector can also take a whole range at once: <code>data_.insert(data_.end(), v.begin(), v.end())</code>. The first argument says where: at the end.
</details>

<details><summary>TODO 4: the largest number was accepted</summary>
You are probably adding <code>n</code> to the position, and the sum wraps. Look at the table in lesson 10. <code>remaining()</code> is there for you.
</details>

<details><summary>TODO 4: the view</summary>
<code>data_.subspan(position_, n)</code>, as in lesson 10. Take it before you move the position.
</details>

<details><summary>TODO 5: a gentle hint</summary>
"4, 7, 2" from lesson 7, with 256 in place of 10. Get all the bytes with one call, <code>bytes(size)</code>, and loop over that view.
</details>

<details><summary>TODO 5: only u64 gives a strange, large number</summary>
You are shifting a single byte to its place, and that happens in an <code>int</code> (lesson 4). Keep the result in a <code>std::uint64_t</code>, shift <em>that</em> by 8, and add the next byte.
</details>

<details><summary>TODO 6: a gentle hint</summary>
Three steps. Mask off everything above the field. Ask whether the top bit of the field is set. If it is, subtract 2 to the power of <code>bits</code>.
</details>

<details><summary>TODO 6: only the width 32 fails</summary>
<code>1u &lt;&lt; 32</code> is undefined (lesson 4). Do the work in 64 bits: <code>std::int64_t{1} &lt;&lt; bits</code> is fine for each width here. Cast to <code>std::int32_t</code> at the end.
</details>

<details><summary>TODO 7: how do I get the offset?</summary>
It has four nibbles, at the shifts 12, 8, 4 and 0. Each one is an index into <code>"0123456789abcdef"</code>, as in <code>demos/text_bytes.cpp</code>.
</details>

<details><summary>TODO 7: a strong hint</summary>
Two loops. The outer one runs over the line starts: 0, 16, 32 and so on. The inner one <em>always</em> runs 16 times. For each cell: add the extra space if it is cell 8, and then either three spaces or the byte. Collect the text column in a second string, and append it after the inner loop.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 04
pi@sentinel:~/course/code $ SAN=1 ./check.sh 04
```

The tests compare your bytes with bytes that were worked out by hand. This is what you see if `u16` writes the low byte first:

```text
  FAIL  TODO 1: u16 writes the high byte first
        test_bytes.cpp:86: hex(ByteWriter().u16(0x012C).view()) was 2c 01, expected 01 2c
```

For the hexdump, both versions stand below each other, and a `^` marks the first difference. The lab is finished when both commands end with `13/13 passed` and `6/6 passed`.

## On the bench

The program `lab_report` is `report.cpp`, built with *your* header. `check.sh` builds in a folder of its own, so bring `build/m04` up to date first. Then write a report into a file, and look at it with a tool that has never heard of your header:

```text
pi@sentinel:~/course/code $ cmake --build build/m04 -j2
pi@sentinel:~/course/code $ mkdir -p ~/bench
pi@sentinel:~/course/code $ ./build/m04/lab_report encode 7 300 5 -200 porch > ~/bench/report.bin
pi@sentinel:~/course/code $ od -A x -t x1z ~/bench/report.bin
000000 07 01 2c 05 ff 38 05 70 6f 72 63 68              >..,..8.porch<
00000c
```

Compare this with your paper. Now decode it. Expected on the Pi: these two lines, and red and green are lit for three seconds. (Without the breadboard, write `NK_SIM=1` in front of `./build/m04/lab_report`.)

```text
pi@sentinel:~/course/code $ ./build/m04/lab_report decode < ~/bench/report.bin
0000  07 01 2c 05 ff 38 05 70  6f 72 63 68              |..,..8.porch|
node 7 (porch), report 300, lamps 5, -2.00 C
```

Last, cut the message off, and see your `ParseError` at work. `head -c 9` passes on the first 9 bytes only:

```text
pi@sentinel:~/course/code $ head -c 9 ~/bench/report.bin | ./build/m04/lab_report decode
0000  07 01 2c 05 ff 38 05 70  6f                       |..,..8.po|
bad report: message ends too early
```

The LEDs stay dark. The words after `bad report:` are the text of your own exception.

Look into `report.cpp` once, at the places where it doesn't trust its input. It reads at most one byte more than the largest report has, however much the other side sends. It prints a name through the filter of the dump, because a stranger has chosen those bytes. And the limit of 255 for a name counts bytes: `é` needs two.

> **Pi 4B limit:** The lamps field is checked when the report is written: `encode 7 300 8 …` is refused, because the breadboard has three LEDs and 8 would need a fourth.

## Stretch goals

- Write a program that tries every cut: decode the first 0, 1, 2 … bytes of a report. Each short version must end in a `ParseError`.
- Add an alarm flag and a count of retries to `report.cpp`, packed into the status byte as in lesson 3.
- If you have a Linux PC, decode the Pi's report there, as shown below. If your header is right, both machines agree.

**The Pi's report on a PC.** The PC needs the tools, the course, and two files from your Pi: the report, and the header that *you* completed. A fresh copy of the course has only the starter with its TODOs. Leave the Pi's `build` folder where it is, because its programs are made for the Pi's processor.

Finish "On the bench" on the Pi first. Then type all of this **on the PC** (Debian or Ubuntu). If the course is there already, use `git -C ~/course pull` in place of `git clone`:

```sh
sudo apt install -y build-essential cmake git
git clone https://github.com/mf0zz13/pi-iot-networking-cpp ~/course
cd ~/course/code
scp pi@sentinel.local:bench/report.bin ~/report.bin
scp pi@sentinel.local:course/code/m04-bytes/lab/starter/include/nk/bytes.hpp m04-bytes/lab/starter/include/nk/
cmake -S m04-bytes -B build/m04
cmake --build build/m04 --target lab_report
NK_SIM=1 ./build/m04/lab_report decode < ~/report.bin
```

The dump and the line below it must be the same as on the Pi. In place of light you see `[red] ON` and `[green] ON`. If it says `error: TODO 7: hexdump`, your header has not arrived: repeat the second `scp` and the build.
