# Ask the right question: registers, datasheets and transactions

**Where we are.** In lesson 2, `i2cdetect` found somebody behind door `0x48`. But "somebody is there" is not a temperature. The chip holds several values, and this lesson shows how to ask for a certain one, and how to do that from C++.

## A cabinet with four drawers

Behind the door stands a small cabinet with numbered drawers. You can't shout "temperature!" at it, because the chip knows no words. You say "drawer 0", and then "give me what is inside".

> **Key term — register:** a small numbered storage place inside a chip. Some registers hold results, others hold settings. Reading and writing registers is how a program uses almost every I2C chip.

How do you know what lies in drawer 0? From the maker.

> **Key term — datasheet:** the maker's document about a chip: electrical limits, addresses, registers, timing. It is written for people who need one answer, not for reading from front to back.

## Five questions for a datasheet

The TMP102 datasheet is a free PDF from Texas Instruments, a few dozen pages long. Don't read it. Question it. The same five questions work for every sensor you will ever connect:

| Question | Where to look | Our answer |
|---|---|---|
| What voltage may it get? | "absolute maximum" and "recommended" tables | works at 1.4 to 3.6 V; damage is possible above 4 V |
| Which address? | "address", often a small table | `0x48`, if `ADD0` is on GND |
| Which registers are there? | "register map" or "pointer register" | four, see below |
| How are the bits arranged? | the page of the register you want | 12 bits, high byte first, see lesson 4 |
| How often is there a new value? | "conversion time", "conversion rate" | four times a second, unless you change it |

Two of these protect the hardware, two tell you what to send, and the last tells you how fast to ask. Our whole register map fits into four lines:

| Register | Content | Read or write | We use it for |
|---|---|---|---|
| `0x00` | the last temperature | read | every reading |
| `0x01` | configuration: speed, sleep, alarm | both | a health check |
| `0x02` | lower alarm limit | both | nothing |
| `0x03` | upper alarm limit | both | nothing |

Every register is two bytes wide. After power-up, register `0x01` contains `60 a0`. That is handy: if you read `60 a0` there, then the wiring, the address and the byte order are all right, whatever the weather. We never write to the configuration. The settings after power-up suit us, and a chip that nobody has configured can't be configured wrongly.

## The conversation

To read register 0, the Pi has to do two things: *write* the register number and then *read* two bytes. On the wire:

```text
 start  48+write  ack   00  ack
 start  48+read   ack   17  ack   50  nack   stop

 Pi says:   "48, drawer 0"     "48, give me two bytes"
 chip says:                     17 50
```

The answers in the ninth tick change sides here. While the Pi sends, the chip acknowledges. While the chip sends, the Pi does. It acknowledges `17`, which means "go on", and leaves the wire high after `50`, which means "that was enough".

Look at the second line. It begins with another start, but there was no stop before it. This is called a **repeated start**, and it means: I am not finished, the bus is still mine.

That matters more than it seems. The chip remembers which drawer was named last. Suppose your program names drawer 0, stops, and then reads. A stop does not make the chip forget, so on a quiet bus you even get the right bytes. But between the two, another program on the Pi could name drawer 1. You would then read `60 a0` and believe that it is 96.6 °C outside. **Both messages must travel as one transaction**, and nobody can get in between.

> **Key term — transaction:** everything from the first start to the stop. The bus belongs to one conversation for that long.

Writing a register needs only one message: the register number, then the data, all in the direction Pi to chip.

## How to say it to Linux

You already know `ioctl` as "ask a driver for something that is neither `read` nor `write`". For I2C the request is called `I2C_RDWR`. You describe each message in a small struct from `linux/i2c.h`:

| Field of `i2c_msg` | Meaning | First message | Second message |
|---|---|---|---|
| `addr` | the 7-bit address | `0x48` | `0x48` |
| `flags` | `0` = write, `I2C_M_RD` = read | `0` | `I2C_M_RD` |
| `len` | number of bytes | `1` | `2` |
| `buf` | pointer to the bytes | the register number | an empty buffer |

An array of these goes into an `i2c_rdwr_ioctl_data`, together with their number. One `ioctl` call is one transaction. The kernel adds starts, address bytes, ACKs and the stop.

> **Common mistake:** `buf` is a pointer, and the struct does not own what it points to. The buffers must still be alive when `ioctl` runs. And for a read, the buffer must already have `len` bytes of room, because the kernel writes into it. An empty vector has no room.

When nobody answers the address, `ioctl` returns −1 and `errno` tells you why. Here the Pi has a habit of its own: its driver reports `EREMOTEIO`, "Remote I/O error". Many other machines report `ENXIO`, "No such device or address", for the same silence. In the lab you turn the first into the second, so the rest of your program needs only one name for "nobody home".

## See it in C++

```cpp
// Lesson 3 — read two registers of the TMP102, and show the bytes exactly as they arrive.
//   raw_registers [DEVICE]
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>

#include <cstdint>
#include <exception>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

void show_register(int bus, std::uint8_t number, const std::string& name) {
  std::uint8_t question[1] = {number};   // the register we want
  std::uint8_t answer[2] = {};           // room for what the chip sends back

  i2c_msg messages[2] = {};              // {} sets every field to zero
  messages[0].addr = 0x48;
  messages[0].flags = 0;                 // 0 = write: the bytes go from the Pi to the chip
  messages[0].len = 1;
  messages[0].buf = question;
  messages[1].addr = 0x48;
  messages[1].flags = I2C_M_RD;          // read: the bytes come from the chip
  messages[1].len = 2;
  messages[1].buf = answer;

  i2c_rdwr_ioctl_data transaction{messages, 2};   // both messages, one transaction
  if (::ioctl(bus, I2C_RDWR, &transaction) < 0) nk::throw_errno("read register " + name);

  std::cout << name << "\n" << nk::hexdump(answer);
}

int main(int argc, char** argv) {
  try {
    const std::string path = argc > 1 ? argv[1] : "/dev/i2c-1";
    const nk::UniqueFd bus(::open(path.c_str(), O_RDWR | O_CLOEXEC));
    if (!bus) nk::throw_errno("open " + path);
    show_register(bus.get(), 0x00, "temperature");
    show_register(bus.get(), 0x01, "configuration");
  } catch (const std::exception& problem) {
    std::cerr << "error: " << problem.what() << "\n";
    return 1;
  }
}
```

- **`std::uint8_t question[1]`** and **`answer[2]`** live until the function ends, so they outlive the `ioctl`.
- **`i2c_msg messages[2] = {};`** sets every field to zero. A forgotten field is then 0 and not random.
- **`I2C_M_RD`** turns the direction round. It is the only difference in kind between the two messages.
- **`nk::throw_errno`**, your function from module 02, turns the failure into an exception that names the register.
- **`nk::hexdump(answer)`** shows the bytes as they arrived. An array converts to a `ByteView` by itself, and so does a `Bytes` vector. You can pass either one to a function that wants a `ByteView`. When you talk to a new chip, always look at the raw bytes first and calculate later.

## Run it

You need no `sudo`, because your user is in the group `i2c`. Expected on the Pi, in a room of a little over 23 °C:

```text
pi@sentinel:~/course/code $ ./build/m05/raw_registers
temperature
0000  17 50                                             |.P|
configuration
0000  60 a0                                             |`.|
```

Your first line will differ, and the second should not. The text column is only the hexdump doing its duty. These bytes are not text.

Without a sensor on the bus, the Pi says:

```text
error: read register temperature: Remote I/O error
```

There is also a tool that makes the same conversation without any C++. It is a good second opinion when your own code fails. Read `w1@0x48 0x00` as "write 1 byte to 48, the byte 00", and `r2` as "then read 2":

```text
pi@sentinel:~ $ i2ctransfer -y 1 w1@0x48 0x00 r2
0x17 0x50
```

> **Coming from C#:** In C# a device library would hand you an object with a `Temperature` property, and somewhere below it exactly this conversation takes place. On Linux you can do it in twenty lines, with no library at all. When the property returns nonsense one day, you know where to look.

> **Pi 4B limit:** At 100,000 bits per second, one reading takes five bytes with their ACKs, about 45 bits, so roughly half a millisecond. Your program sleeps in the `ioctl` meanwhile. That is nothing for one sensor. It would be a lot for a program that reads in an endless loop, and since there are only four new values per second, there is no reason to.

> **On the bench:** Run `raw_registers`, then breathe warm air on the breakout for a few seconds and run it again. The first byte should go up by one or two. Each step of the first byte is one whole degree.

## Check yourself

1. Why are the register number and the read sent in one transaction?

<details><summary>Answer</summary>The chip remembers the last register number. Between two separate transactions, another program could name a different register, and you would read the wrong one without any error.</details>

2. You read register <code>0x01</code> and get <code>60 a0</code>, but the temperature looks wrong. Is it a wiring problem?

<details><summary>Answer</summary>Hardly. The bytes of a known register came through correctly, so wires and address are fine. Look at the code that turns the bytes into degrees.</details>

3. Which bytes travel from the Pi to the chip, after the address byte, when you write <code>60 a0</code> into register 1?

<details><summary>Answer</summary><code>01 60 a0</code>, in one message: the register number first, then the data.</details>

## Recap

- A chip is a small table of numbered registers, and the datasheet tells you what is in them. Go there with questions.
- Reading a register means: write its number, then read, in one transaction.
- `i2c_msg` describes one message, and `ioctl` with `I2C_RDWR` sends the whole transaction.

You hold two bytes, `17 50`. The next lesson turns them into 23.3125 °C, and also into numbers below zero.
