# Numbered drawers: registers and the datasheet

**Where we are.** `i2cdetect` found somebody behind door `0x48`. A temperature it did not bring, because the chip holds more than one value and doesn't guess which one you want. This lesson shows what is inside, where you look it up, and how the chip remembers your question. The next lesson then asks the real one.

## A cabinet behind the door

Behind the door stands a small cabinet with numbered drawers. You can't call "temperature!", because the chip knows no words. You say "drawer 0", and then "give me what is in it".

> **Key term — register:** a small numbered storage place inside a chip. Some registers hold results, others hold settings. Nearly every I2C chip is used by reading and writing its registers.

The TMP102 has four, each two bytes wide:

| Register | Holds | You may | After power-up |
|---|---|---|---|
| `0x00` | the last temperature | read | a moment later: your room |
| `0x01` | configuration: speed, sleep, alarm | read and write | `60 a0` |
| `0x02` | lower alarm limit | read and write | `4b 00` |
| `0x03` | upper alarm limit | read and write | `50 00` |

## Five questions for a datasheet

Who says so? The maker.

> **Key term — datasheet:** the maker's document about a chip: limits, addresses, registers, timing. It is written for people who need one answer, and not for reading from front to back.

The TMP102 datasheet is a free PDF from Texas Instruments, a few dozen pages long. Don't read it. Question it. The same five questions work for every sensor that you will ever connect:

| Question | Where to look | Our answer |
|---|---|---|
| Which voltage? | "recommended operating conditions" | 1.4 to 3.6 V |
| Which address? | "address", often a small table | `0x48`, with `ADD0` on GND |
| Which registers? | "register map", "pointer register" | the four above |
| How are the bits arranged? | the page of the register you want | 12 bits, high byte first (lesson 7) |
| How often is there a new value? | "conversion rate" | 4 times a second after power-up |

The first answer protects the hardware, and the next three tell you what to send. The last one tells you how fast to ask. Search the PDF for these words, and check our answers while you are there. Module 04 taught you to distrust bytes from strangers. A course can be wrong as well.

## What `60 a0` tells you

You can read the configuration with the tools from module 04. Three of its fields are interesting today:

```text
 60 a0  =  0 11 0 0 0 0 0    10 1 0 0 0 0 0
             |               |  |
             |               |  '-- alarm:  1 = all is calm
             |               '-- speed:  10 = 4 per second
             '-- width:  11 = 12 bits
```

If you change the two speed bits, the chip measures slower (`00` is once in 4 seconds, `01` once a second) or faster (`11` is 8 times a second). We never write to this register. The settings after power-up suit us, and a chip that nobody configures can't be configured wrongly.

The third field is no setting. It is a message *from* the chip. It turns to 0 when the temperature reaches the upper alarm limit, and back to 1 when it falls below the lower one. Only the chip can change it, and the two width bits are fixed as well.

That makes `60 a0` useful in another way. The temperature is different every day, so a wrong one is hard to spot. Here you know in advance what to expect: **in a normal room, after power-up, register 1 says `60 a0`.** If it does, your call reached a chip, the chip understood the number of the register, and the bytes came in the right order. If it says something else, look for the reason: somebody has written to it, or the chip is as hot as 80 °C and says `60 80`. It can't tell you whether the wire at pin 1 holds. That stays a job for your eyes (lesson 4).

## The chip has a finger

How do you say "drawer 0"? You **write** one byte to the chip, the number of the register. The chip puts a finger on that drawer. When you read, you get what is under the finger.

| The Pi sends | The chip does |
|---|---|
| write `01` | finger on register 1 |
| read 2 bytes | sends the content of register 1 |
| write `02 19 00` | finger on register 2, and `19 00` goes into it |

The finger stays where it is until you move it. Datasheets call it the **pointer register**.

## A chip made of memory

You can build such a cabinet in C++, and you should: a chip that you write yourself also says what the real one never will, for example −10 °C on a warm desk. For the drawers you need a table from numbers to bytes. The standard library has one, `std::map`, in `<map>`. It connects **keys** with **values**:

| Code | Meaning |
|---|---|
| `std::map<std::uint8_t, Bytes> registers;` | a table: the key is a register number, the value is some bytes |
| `registers[0x02] = value;` | store under this key; an old value is replaced |
| `auto found = registers.find(0x02);` | look a key up, and change nothing |
| `found == registers.end()` | true if the key isn't there |
| `found->second` | the value that was found (`found->first` is the key) |

`find` returns a position in the table. `end()` is the position behind the last entry, and means "not found".

> **Coming from C#:** This is `Dictionary<byte, byte[]>`, with a trap. In C#, reading a missing key throws. In C++, `registers[9]` **creates** an entry with an empty value, and returns that. Use `find` when you only want to look.

## See it in C++

```cpp
// A chip is a small table of numbered registers, and it remembers which number was named last.
//   drawers        one program talks to the chip
//   drawers two    two programs talk to it at the same time
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <string_view>
#include <vector>

using Bytes = std::vector<std::uint8_t>;

// Plays the TMP102, with the values that its registers have after power-up, in a warm room.
class PretendChip {
 public:
  // The first byte names a register. If more bytes follow, they are stored there.
  void write(const Bytes& message) {
    pointer_ = message.at(0);
    if (message.size() > 1) registers_[pointer_] = Bytes(message.begin() + 1, message.end());
  }

  // Sends what the named register holds.
  Bytes read() const {
    const auto found = registers_.find(pointer_);
    if (found == registers_.end()) return {0xFF, 0xFF};   // our own rule for a drawer that isn't there
    return found->second;
  }

 private:
  std::map<std::uint8_t, Bytes> registers_{
      {0x00, {0x17, 0x50}}, {0x01, {0x60, 0xA0}}, {0x02, {0x4B, 0x00}}, {0x03, {0x50, 0x00}}};
  std::uint8_t pointer_ = 0x00;
};

void show(std::string_view what, const Bytes& bytes) {
  std::cout << std::left << std::setw(27) << what << std::right << std::hex << std::setfill('0');
  for (const std::uint8_t b : bytes) std::cout << ' ' << std::setw(2) << int{b};
  std::cout << std::dec << std::setfill(' ') << "\n";
}

void one_program() {
  PretendChip chip;
  chip.write({0x01});
  show("name 1, read", chip.read());
  show("read again, naming nothing", chip.read());
  chip.write({0x00});
  show("name 0, read", chip.read());
  chip.write({0x02, 0x19, 0x00});
  show("write 19 00 into 2, read", chip.read());
  chip.write({0x09});
  show("name 9, read", chip.read());
}

void two_programs() {
  PretendChip chip;
  chip.write({0x00});   // program A names the temperature ...
  chip.write({0x01});   // ... and program B gets in between
  show("B wanted 1, and reads", chip.read());
  show("A wanted 0, and reads", chip.read());
}

int main(int argc, char** argv) {
  if (argc > 1 && std::string_view(argv[1]) == "two") {
    two_programs();
  } else {
    one_program();
  }
}
```

- `pointer_` is the finger. `write` always moves it. `read` never does, and that is why `read` can be `const`.
- `message.at(0)` is the first byte. Unlike `message[0]`, `at` checks, and throws if there is none.
- `Bytes(message.begin() + 1, message.end())` makes a new vector from the rest of the message.
- What if a program asks for a register that doesn't exist? The TMP102 knows only the numbers 0 to 3, and its datasheet doesn't promise an answer to any other. So we make a rule for the pretend chip: `ff ff`, as if nobody pulled the wire. The pretend bus of the lab keeps to it too. A real chip may do something else. And a chip that is *missing* sends no bytes at all: that call ends with an error in its ninth tick (lesson 2).

## Run it

If you took a wire out at the end of lesson 4, you have logged in again since, and the first line takes you back:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ ./build/m05/drawers
name 1, read                60 a0
read again, naming nothing  60 a0
name 0, read                17 50
write 19 00 into 2, read    19 00
name 9, read                ff ff
```

The second line is the one to remember. We named no register, and got the same one again: the finger had not moved. In the fourth line we *wrote* to register 2, and the finger went there with it. The last line is our own rule, and no promise about the real chip.

**On paper.** You have stored a new lower limit, and now you want to see the configuration. The chip is fresh from power-up. Fill in the question marks:

| | The Pi sends | Finger on register | The chip sends |
|---|---|---|---|
| 1 | write `02 19 00` | ? | nothing |
| 2 | read 2 bytes | ? | ? |
| 3 | write `01` | ? | nothing |
| 4 | read 2 bytes | ? | ? |

<details><summary>Answer</summary>1: the finger goes to register 2, and <code>19 00</code> is stored there. 2: it is still on 2, so the chip sends <code>19 00</code>, what you have just written, and not the configuration. 3: the finger goes to 1. Nothing is stored, because no data follows the number. 4: it is still on 1, and the chip sends <code>60 a0</code>. A write moves the finger too. Whoever wants another drawer has to name it, also right after a write.</details>

> **Pi 4B limit:** One reading of the temperature takes 5 bytes on the wire, with an ACK or NACK after each (you see them in lesson 6). That is 45 ticks, or about half a millisecond at 100,000 ticks per second. For one sensor that is nothing. But there are only four new values per second, so a loop that reads as fast as it can keeps the bus busy for nothing.

> **On the bench:** Open the datasheet on your computer (search for "TMP102 datasheet", and take the PDF from ti.com). Find the page with the power-up value of the configuration register, and the table of the conversion rates. Compare them with this lesson.

## Check yourself

1. The Pi writes `03` and reads two bytes. Then it reads two bytes again, without writing. What does it get the second time?

<details><summary>Answer</summary>Register 3 again, the upper alarm limit. The finger stays until it is moved.</details>

2. What does the chip do with the message `01 60 e0`?

<details><summary>Answer</summary>It puts its finger on register 1 and takes over the settings from the two bytes. <code>e0</code> is <code>1110 0000</code>, so the speed bits are now <code>11</code>: eight measurements per second. The width bits and the alarm bit can only be read. What you send in their places changes nothing.</details>

3. A map has no entry for register 9. What is the difference between `registers.find(9)` and `registers[9]`?

<details><summary>Answer</summary><code>find</code> returns <code>end()</code> and changes nothing. <code>registers[9]</code> adds an empty entry. From then on the table claims that register 9 exists.</details>

## Recap

- A chip is a table of numbered registers. You write a number, and then you read.
- The chip keeps its finger on the register that was named last.
- The datasheet answers five questions. In a normal room, after power-up, `60 a0` in register 1 shows that you are talking to the chip properly.

The finger that stays is convenient, as long as you are the only one who asks. What if you aren't?
