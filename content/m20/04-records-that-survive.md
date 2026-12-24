# Records that survive: append only, with a checksum

**Where we are.** You can replace a file so that it is never half finished. But writing the whole file for each new reading would be absurd: a thousand old readings, written again, to add one. This lesson builds a file that only ever grows at the end, and that can tell after a crash which part of it is good.

## The ship's log

A ship's log is written with a pen, line below line. Nobody goes back to change a line. If the ship goes down in the middle of a sentence, one sentence is damaged. Everything above it is as good as before.

That is the idea of an **append-only** file. New records go to the end, and nothing that is already there is ever touched. So a power cut can damage only the end. Two questions remain for the program that reads the file later:

1. Where does one record stop and the next one begin?
2. Is the last record complete, and is it what was written?

The first is module 09's framing problem, with a file in place of a socket. The answer is the same: a length in front. For the second we add a checksum.

```text
 0        4        8                        8 + length
 +--------+--------+------------------------+--------+--
 | length | CRC-32 |     the record         | length | …
 | u32    | u32    |     (length bytes)     |        |
 +--------+--------+------------------------+--------+--
   big-endian, like everything else in this course
```

> **Key term — torn record:** a record of which only the first part reached the file before the power failed or the program died.

## Why the length is not enough

If the file ends before the promised number of bytes, the record is torn, and the length shows it. But a card does not write byte by byte. It writes blocks, and it may be interrupted in the middle of one, or write them in another order than you did. After a power cut, a file can have the right length and wrong bytes in it. A row of zeros at the end is a classic.

> **Key term — CRC-32:** a 32-bit number calculated from all the bytes of a record. Change one bit of the record, and the number is completely different. The writer stores it, the reader calculates it again, and the two must agree.

A CRC is the remainder of a long division, done with exclusive-or instead of subtraction. You do not need the mathematics to use it, only these facts:

| Question | Answer |
|---|---|
| Does it find one flipped bit? | always |
| Does it find a torn or mixed-up record? | nearly always: about 1 in 4 billion slips through |
| Does it stop an attacker? | **no**, anybody can calculate a new CRC. Use a hash with a key, or a signature (module 16) |
| Who else uses this one? | Ethernet frames, zip files, PNG pictures |
| How do I know that mine is right? | the text `123456789` must give `CBF43926` |

An empty record needs care. Its length is 0, and the CRC of nothing is 0 as well. On the card that is eight zero bytes, which looks exactly like that row of zeros. So we agree: there are no empty records, and a length of 0 means "damaged".

## See it in C++

`demos/torn_log.cpp` contains a writer that is easy to interrupt and a reader that is hard to fool:

```cpp
// A log file whose writer may die at any moment, and a reader that can tell what is left.
//   torn_log write FILE     adds records slowly, one byte at a time, until you kill it
//   torn_log read FILE      lists the good records and says how the file ends
#include <fcntl.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;

// The CRC-32 of Ethernet, zip and PNG, one bit at a time.
std::uint32_t crc32(nk::ByteView data) {
  std::uint32_t crc = 0xFFFFFFFF;
  for (const std::uint8_t byte : data) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit) crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320 : crc >> 1;
  }
  return ~crc;
}

// [u32 length][u32 crc][bytes], big-endian
nk::Bytes encode(std::string_view text) {
  nk::ByteWriter out;
  out.u32(static_cast<std::uint32_t>(text.size())).u32(crc32(nk::as_bytes(text))).text(text);
  return out.take();
}

void write_slowly(const std::string& path) {
  // O_APPEND: every write goes to the end. Nothing that is already in the file is ever touched.
  const nk::UniqueFd fd(::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644));
  if (!fd) nk::throw_errno("open " + path);
  for (int number = 1;; ++number) {
    for (const std::uint8_t byte : encode("reading " + std::to_string(number) + ": 21.5 C")) {
      if (::write(fd.get(), &byte, 1) != 1) nk::throw_errno("write");
      std::this_thread::sleep_for(5ms);   // gives you time to hit the middle of a record
    }
  }
}

void read_back(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) nk::throw_errno("open " + path);
  const nk::Bytes data(std::istreambuf_iterator<char>(file), {});
  nk::ByteReader in(data);
  while (in.remaining() > 0) {
    const std::size_t start = in.position();
    if (in.remaining() < 8) {
      std::cout << "torn at byte " << start << ": only " << in.remaining() << " bytes of a header\n";
      return;
    }
    const std::uint32_t length = in.u32();
    const std::uint32_t crc = in.u32();
    if (length == 0 || length > in.remaining()) {
      std::cout << "torn at byte " << start << ": header promises " << length << " bytes, "
                << in.remaining() << " are there\n";
      return;
    }
    const nk::ByteView record = in.bytes(length);
    if (crc32(record) == crc) std::cout << "ok       " << nk::to_text(record) << "\n";
    else std::cout << "damaged  " << nk::to_text(record) << "\n";
  }
  std::cout << "clean end at byte " << in.position() << "\n";
}

int main(int argc, char** argv) {
  const std::string what = argc == 3 ? argv[1] : "";
  if (what != "write" && what != "read") {
    std::cerr << "usage: torn_log write|read FILE\n";
    return 2;
  }
  try {
    what == "write" ? write_slowly(argv[2]) : read_back(argv[2]);
  } catch (const std::exception& problem) {
    std::cerr << "torn_log: " << problem.what() << "\n";
    return 1;
  }
}
```

- **`crc32`** pushes each byte through eight steps. `0xEDB88320` is the divisor that everybody agreed on for this CRC. Faster versions use a table. Ours takes a few microseconds for a reading, and nobody will notice.
- **`O_APPEND`** makes the kernel put every write at the current end of the file.
- **`write_slowly`** writes one byte at a time, with a pause. That is a trick for this demo. If a program writes a whole short record with *one* `write`, a `kill` practically cannot hit the middle: the kernel finishes the call first. A power cut can. The slow writer lets a `kill` do what otherwise only a power cut does.
- **`read_back`** checks before it trusts. Fewer than 8 bytes: no header. A length that is 0 or larger than the rest: stop. Only then does it take the bytes and compare the CRC.
- `length > in.remaining()` is the check from module 04. The length comes from a damaged file. It may be any number up to 4 billion.

## Run it: kill the writer in mid-record

`&` starts a program in the background, and `$!` is the process id of that program:

```text
pi@sentinel:~/course/code/build/m20 $ ./torn_log write /tmp/t.log & sleep 1; kill -9 $!
pi@sentinel:~/course/code/build/m20 $ ./torn_log read /tmp/t.log
ok       reading 1: 21.5 C
ok       reading 2: 21.5 C
ok       reading 3: 21.5 C
ok       reading 4: 21.5 C
ok       reading 5: 21.5 C
ok       reading 6: 21.5 C
ok       reading 7: 21.5 C
torn at byte 175: header promises 17 bytes, 13 are there
```

The writer died four bytes before the end of record 8. Seven records are good, and we know that they are. (Your shell also prints lines such as `[1] 4711` and `Killed` about the background job. They are left out here.)

So far, so good. Now do what a device does after a crash. Start the writer again, on the same file, and kill it again:

```text
$ ./torn_log write /tmp/t.log & sleep 1; kill -9 $!
$ ./torn_log read /tmp/t.log
ok       reading 1: 21.5 C
…
ok       reading 7: 21.5 C
damaged  reading 8: 21   
torn at byte 200: header promises 90820796 bytes, 184 are there
```

Look at that. The second run wrote seven more good records. All of them are in the file, and none can be read. The torn record promised 17 bytes, so the reader took the 13 that were there and four that belong to the next record. From then on it reads headers in the wrong places. "90820796 bytes" is a CRC, read as a length.

> **Common mistake:** Checking for damage when you read, but not repairing it before you write. The torn record costs you one reading. The records you add behind it cost you everything from then on.

So the rule for the start of the program is: read the file, and if anything is damaged, bring it back to a clean state **before** the first new record. There are two ways:

| Repair | How | Good for |
|---|---|---|
| cut | `ftruncate(fd, size)` at the end of the last good record | a log where only the end can be bad. The tutorial does this |
| rewrite | copy the good records to a new file, then `fsync` and `rename` as in lesson 3 | files from which old records should disappear as well. The lab does this |

`ftruncate` sets the size of an open file. Everything behind it is gone.

A record in the *middle* with a wrong CRC is another case. Its length may be fine. Then we know where the next record begins, and can skip the bad one and keep the rest. Only when the length itself makes no sense is there no way to go on.

> **On the bench:** Delete the file, and do the kill five times in a row with different pauses (`sleep 0.7`, `sleep 1.3`). Predict before each `read` whether anything after the first crash will be readable.

## Check yourself

1. The file has 40 bytes. The first record has a length of 20. How many bytes are left for the second one, and what does the reader say if its header promises 20?

<details><summary>Answer</summary>The first record takes 8 + 20 = 28 bytes, so 12 are left. The header of the second takes 8 of them, and 4 remain. 20 is more than 4: torn, starting at byte 28.</details>

2. One bit flips inside the *length* of record 3, in a file with ten good records. What is lost?

<details><summary>Answer</summary>Records 3 to 10. The length is wrong, so nobody can know where record 4 begins. With a flipped bit in the bytes or in the CRC, only record 3 would be lost.</details>

3. Why is the CRC in front of the bytes and not behind them?

<details><summary>Answer</summary>Both work. In front, the header has a fixed size and everything we need for checking is known before the bytes come. Many formats put it behind, because the sender can then calculate it while sending.</details>

## Recap

- An append-only file can only be damaged at its end, unless the card itself makes a mistake.
- A length finds the next record, and a CRC-32 tells good bytes from bad ones. It is no protection against attackers.
- Repair the file before you add to it.

You can keep readings safe now. The last question is what that costs, because every `fsync` takes a little of the card's life.
