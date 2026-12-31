# Nobody in between: one transaction

**Where we are.** To read a register you first name it, and then read (lesson 5). The chip keeps its finger on the register that was named last. On your desk one program does both, and all is well. But a Pi runs many programs, and all members of the group `i2c` may use the bus. This lesson shows what happens when two of them ask at once, and how to prevent it from C++.

## A wrong answer without an error

`drawers` has a second part, with two programs that share one chip. Here it is again:

```cpp
void two_programs() {
  PretendChip chip;
  chip.write({0x00});   // program A names the temperature ...
  chip.write({0x01});   // ... and program B gets in between
  show("B wanted 1, and reads", chip.read());
  show("A wanted 0, and reads", chip.read());
}
```

```text
pi@sentinel:~/course/code $ ./build/m05/drawers two
B wanted 1, and reads       60 a0
A wanted 0, and reads       60 a0
```

A asked for the temperature and got the configuration. If you decode `60 a0` as a temperature, it is 96.625 °C. No call failed. Nothing in the bytes says that they answer another question.

This bug is hard to find, because it needs bad luck. A program with it may run for months on your desk, and fail on the day when somebody starts a second one.

The picture in the next section shows it step by step.

## Keep the bus until you are done

I2C has a remedy. After naming the register, the Pi does not send a stop. It sends a second **start** at once:

```text
 start  48+write  ack   00  ack
 start  48+read   ack   17  ack   50  nack   stop

 the Pi:    "48, drawer 0"     "48, give me two bytes"
 the chip:                      17 50
```

> **Key term — repeated start:** a new start without a stop before it. It means: I haven't finished, and the bus is still mine.

> **Key term — transaction:** everything from the first start to the stop. During this time nobody else gets the bus.

```visual
file: finger-in-between.html
caption: Before each read: on which drawer is the finger? Then choose "one transaction each".
text: Two programs share one TMP102. A wants register 0, the temperature, and B wants register 1, the configuration. The chip has four drawers: 0 holds 17 50, 1 holds 60 a0, 2 holds 4b 00, 3 holds 50 00. Its one finger is still on drawer 3, from an earlier question. You choose how the programs ask, and there are four steps each time.
  Two transactions each, step 1: A names register 0 and sends a stop. The finger goes to drawer 0, and the bus is free.
  Step 2: B gets in between and names register 1. The finger goes to drawer 1.
  Step 3: B reads two bytes and gets 60 a0, the configuration, as it wanted.
  Step 4: A reads too. The finger is still on drawer 1, so A gets 60 a0 as well and takes it for a temperature, 96.625 °C. No call has failed.
  One transaction each, step 1: A names register 0 and sends no stop. The finger goes to drawer 0, the bus is still A's, and B has to wait.
  Step 2: A sends a second start and reads 17 50, the temperature. Then comes the stop, and the bus is free.
  Step 3: now B names register 1 and keeps the bus. The finger goes to drawer 1.
  Step 4: B reads 60 a0, the configuration, and sends the stop. Both have what they asked for, because nobody got in between.
```

Look at the ninth ticks. There are five, one after each byte, and the side that received the byte answers in it. In the middle of the transaction the roles change:

| Byte | Sent by | Ninth tick | Set by | It means |
|---|---|---|---|---|
| `48`+write | the Pi | low | the chip | I'm here |
| `00` | the Pi | low | the chip | I have it |
| `48`+read | the Pi | low | the chip | I'm here |
| `17` | the chip | low | **the Pi** | go on |
| `50` | the chip | high | **the Pi** | that was enough |

So the last tick is high in every read that went well. It is no error, and it is no message from the chip. The chip can't say "that was all": while it sends, the ninth tick isn't its own. How many bytes travel is the Pi's decision.

Writing a register needs only one message: the register's number, and then the data. `01 60 a0` puts `60 a0` into register 1. There is no change of direction, so there is no second start. Afterwards the finger is on register 1. If you want the temperature next, you have to name register 0 again, in the same transaction as the read.

**On paper.** The Pi writes `01 60 a0`, and SDA stays high in the ninth tick after `a0`. Whose tick is it, and what does the high wire mean?

<details><summary>Answer</summary>The Pi sent this byte, so the tick belongs to the chip. It should have pulled SDA low and didn't: it has not taken the byte. The write failed, and your program gets an error. After the last byte of a <em>read</em>, the same high tick comes from the Pi, and all is well.</details>

## How to say it to Linux

In module 03 you filled in a form and gave it to the kernel with `ioctl`. For I2C the form is called `i2c_msg`, from `linux/i2c.h`. One form describes one message:

| Field | Meaning | First message | Second message |
|---|---|---|---|
| `addr` | the 7-bit address | `0x48` | `0x48` |
| `flags` | `0` = write, `I2C_M_RD` = read | `0` | `I2C_M_RD` |
| `len` | how many bytes | `1` | `2` |
| `buf` | where they are, or where they go | the register number | an empty buffer |

An array of these forms goes into an `i2c_rdwr_ioctl_data`. That is one more form, with two fields: `msgs`, the array, and `nmsgs`, how many messages are in it. **One `ioctl` with the request `I2C_RDWR` is one transaction.** The kernel sends the starts, the address bytes and the stop, and checks every ACK.

The result of the call is a number of messages too: how many were carried out. You gave two, so only a **2** is a success. A negative result is an error, and `errno` has the reason. A 1 would mean that the transaction broke off in the middle, and that nobody has filled your buffer. You may never meet it, but look at what it would do unnoticed: an untouched buffer of zeros decodes to a clean 0 °C.

> **Common mistake:** `buf` is only a pointer. What it points to must still be alive when `ioctl` runs. And for a read there must already be room for `len` bytes, because the kernel writes them there without asking. A new, empty vector has no room.

## See it in C++

```cpp
// Reads two registers of the TMP102 and shows the bytes exactly as they arrive.
//   raw_registers [DEVICE]
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/i2c.h>
#include <sys/ioctl.h>

#include <cstdint>
#include <exception>
#include <iostream>
#include <stdexcept>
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

  const std::string what = "read register " + name;   // before the call: it may change errno
  i2c_rdwr_ioctl_data transaction{messages, 2};       // both messages, one transaction
  const int done = ::ioctl(bus, I2C_RDWR, &transaction);   // how many messages were carried out
  if (done < 0) nk::throw_errno(what);
  if (done != 2) throw std::runtime_error(what + ": the transaction broke off");

  std::cout << name << "\n" << nk::hexdump(answer);
}

int main(int argc, char** argv) {
  try {
    const std::string path = argc > 1 ? argv[1] : "/dev/i2c-1";
    const std::string what = "open " + path;
    const nk::UniqueFd bus(::open(path.c_str(), O_RDWR | O_CLOEXEC));
    if (!bus) nk::throw_errno(what);
    show_register(bus.get(), 0x00, "temperature");
    show_register(bus.get(), 0x01, "configuration");
  } catch (const std::exception& problem) {
    std::cerr << "raw_registers: " << problem.what() << "\n";
    return 1;
  }
}
```

- `question` and `answer` live until the function ends. That is longer than the `ioctl` takes.
- `i2c_msg messages[2] = {};` sets every field to zero. A field that you forget is then 0, and not a random number.
- `I2C_M_RD` turns the direction round.
- `what` is made before the call, as always when a text goes into an error: making it may change `errno`.
- `done < 0` and `done != 2` are two different questions. The first has a reason in `errno`. The second has none, so the program finds its own words.
- `nk::hexdump(answer)` shows the bytes as they arrived. With every new chip, look at the raw bytes first, and calculate later.

## Run it

Expected on the Pi, in a room of a little over 23 °C:

```text
pi@sentinel:~/course/code $ ./build/m05/raw_registers
temperature
0000  17 50                                             |.P|
configuration
0000  60 a0                                             |`.|
```

Your temperature will differ. The configuration should not, in a normal room and as long as nobody has written to it: that is the `60 a0` from lesson 5. (The text column is the hexdump doing its duty. These bytes are no text.)

There is a tool that holds the same conversation without any C++. It is a good second opinion when your own code fails. `w1@0x48 0x00` means "write 1 byte to 48, and it is 00", and `r2` means "then read 2". If the shell can't find it, use its full path, `/usr/sbin/i2ctransfer`. It needs no `sudo`. Expected on the Pi:

```text
pi@sentinel:~ $ i2ctransfer -y 1 w1@0x48 0x00 r2
0x17 0x50
```

The chip goes on measuring in the meantime, so the last digits may differ from those of `raw_registers`.

## When nobody answers

Then `ioctl` returns −1, and `errno` has the reason. On the Pi you can meet three:

| `errno` | Text | What happened on the wires |
|---|---|---|
| `EREMOTEIO` | Remote I/O error | in a ninth tick that belongs to the chip, nobody pulled SDA low |
| `ETIMEDOUT` | Connection timed out | the transaction did not come to its end in time |
| `EIO` | Input/output error | another disturbance, for example SCL was held down too long |

The first one is a habit of the Pi's driver. Many other machines report `ENXIO`, "No such device or address", for the same silence. In the lab you turn the first into the second, so that the rest of a program needs only one name for "nobody home". The other two keep their names: there the bus itself is in trouble, and that needs another repair.

> **Coming from C#:** There, a device library gives you an object with a property `Temperature`. Somewhere below it exactly this conversation takes place. Here you hold it yourself, in one call, without a library. When the property returns nonsense one day, you know where to look.

> **Pi 4B limit:** Your program sleeps inside the `ioctl` until the transaction is over, about half a millisecond at this speed. Linux gives the processor to others meanwhile. But whoever wants the bus has to wait as well, so keep transactions short.

> **On the bench:** Run `raw_registers`. Then breathe on the breakout for a few seconds, and run it again. The first byte should go up by one or two. Each step of the first byte is one whole degree. You will see why in the next lesson.

## Check yourself

1. `ioctl` gets two messages for `0x48`: a write with the byte `03`, and a read with `len` 2. What do you get, right after power-up?

<details><summary>Answer</summary><code>50 00</code>, the upper alarm limit from lesson 5.</details>

2. A colleague calls `ioctl` twice, with one message each. On the desk it works. What do you say?

<details><summary>Answer</summary>There is a stop between the two, so another program can move the finger. Then the bytes come from another register, without any error. Both messages belong into one call.</details>

3. `raw_registers` ends with "Remote I/O error". `bus_check` was happy. Where do you look?

<details><summary>Answer</summary>At the chip's side. The bus works, and nobody answered at <code>0x48</code>. Scan with <code>i2cdetect</code>, and then follow the wires.</details>

## Recap

- Between two transactions, anybody may move the chip's finger. You then get a wrong answer without an error.
- Name the register and read it in one transaction, with a repeated start.
- One `ioctl` with `I2C_RDWR` is one transaction, described by an array of `i2c_msg`. It has worked only if the result is the number of messages that you gave.

Two bytes are on your screen, such as `17 50`, and nobody got in between. Time for the pencil.
