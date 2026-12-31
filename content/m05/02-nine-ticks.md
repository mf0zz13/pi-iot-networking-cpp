# Nine ticks: how the Pi calls a chip

**Where we are.** Lesson 1 gave you two wires that several chips can share without harm, and one question: if a wire is high, does somebody mean a 1, or is nobody there? Before any data travels, the Pi has to call one certain chip and find out whether it is there. This lesson follows that call, bit by bit.

## A corridor with numbered doors

You stand in a corridor with many doors, each with a number. You call out: "Number 48?" Everybody hears you. The person behind door 48 knocks once, and the others stay quiet. Nobody behind a door ever starts a conversation.

The caller is the Pi. The door numbers are **addresses**.

> **Key term — I2C address:** a number of 7 bits that a chip answers to. The maker fixes it. Our TMP102 has `0x48`.

Seven bits give 128 numbers. Sixteen of them are reserved, so 112 are left for chips. We use one.

## The call

At the start the bus rests, and both wires are high. Then the Pi pulls SDA low **while SCL is high**. Inside a byte that never happens, because there SDA changes only while SCL is low. So it is a signal of its own, and every chip on the bus wakes up. It is called **start**.

Now come nine ticks:

```text
 tick   1  2  3  4  5  6  7    8     9
       +--------------------+-----+-----+
 SDA   |  address, 7 bits   | r/w | ack |
       +--------------------+-----+-----+
 pulls       the Pi           Pi    chip

 r/w = 0   the Pi will write
 r/w = 1   the Pi will read
```

- **Ticks 1 to 7:** the address, most significant bit first. Every chip compares it with its own.
- **Tick 8:** the direction. The Pi says whether it will write to the chip or read from it.
- **Tick 9:** the Pi lets go of SDA and listens. The chip with this address pulls SDA low. If there is no such chip, nobody pulls, and the wire stays high.

> **Key term — ACK:** short for "acknowledge", the ninth bit after each byte. Low means "I have it". High is called **NACK**: nobody is there, or the listener wants no more.

This one bit makes I2C pleasant to work with. Software can't tell whether an LED is connected. It can ask an I2C chip. In the lab you turn the missing answer into a C++ exception.

If tick 9 of the address stays high, the call ends there. No data follows, and your program gets an error and no bytes. If the chip has answered, the data follows, one byte and one ACK at a time. From then on a 1 in a data byte is a 1 that the chip means, and no sign of a missing chip. At the end the Pi lets SDA rise while SCL is high. That is **stop**, and the bus rests again.

The ninth tick always belongs to the side that has just *received* the byte. In a call that is the chip. When the chip sends data, it is the Pi (lesson 6).

```visual
file: nine-ticks.html
caption: Before the last step: who will move SDA in tick 9? Then call 0x49, and compare.
text: Above is the Pi with nine places for the nine ticks: seven address bits, the direction bit, and an empty place for the ack. Below is the TMP102, with its own address 1001000 (that is 0x48) and nine places for what it hears. Between them runs the wire SDA, which is high or low. You choose whether the Pi calls 0x48 or 0x49, and there are four steps. At the start the bus rests, and SDA is high.
  Step 1, start: the Pi pulls SDA low while SCL is high. Every chip wakes up.
  Step 2, ticks 1 to 7: the seven address bits go down to the chip, most significant bit first. With 0x48 they are 1001000, and all of them agree with the chip's own address. With 0x49 they are 1001001: the seventh bit differs, so the TMP102 is not meant and stays quiet. The fields follow bit by bit: for each 0 the Pi pulls and SDA is low, and for each 1 nobody pulls and SDA is high. When the step is over, they show tick 7, the last of the seven: low for 0x48, high for 0x49.
  Step 3, tick 8: the direction bit 0 goes down. It means that the Pi will write.
  Step 4, tick 9: the Pi lets go of SDA and listens. With 0x48 the TMP102 pulls SDA low, and a 0 goes up to the Pi. That is the ACK: somebody is there. With 0x49 nobody pulls. SDA goes high, and the Pi reads a 1. That is the NACK: nobody is there.
  In the first eight ticks every bit goes from the Pi to the chip. In the ninth the only bit goes the other way, or none comes at all.
```

## One chip, two numbers

The Pi sends the address and the direction bit together, as one byte. So the address moves up by one place, and the direction fills the free place at the bottom. That is "shift up, then join" from module 04:

```text
 0x48            =   100 1000
 0x48, write     =  1001 0000   = 0x90
 0x48, read      =  1001 0001   = 0x91
```

> **Common mistake:** Taking `0x90` for the address. Some web pages and older libraries give the whole byte and call it the "8-bit address". Linux always wants the 7 bits: `0x48`. You recognize the byte by its partner: the page calls an even number the write address and the next one the read address, like `0x90` and `0x91`. Shift either of them right by 1. Two neighbours alone prove nothing. `0x48` and `0x49` are two real 7-bit addresses, for two settings of the same kind of chip, and you shift neither.

**On paper.** Another sensor has the address `0x76`. Which byte does the Pi send before it reads from it? The answer is in question 1.

## See it in C++

`demos/address_byte.cpp` builds the byte and plays the ninth tick:

```cpp
// The first nine ticks of an I2C message: seven address bits, one direction bit, and the tick
// in which a chip can say "that's me".
#include <cstdint>
#include <iostream>
#include <vector>

enum class Direction { Write = 0, Read = 1 };

std::uint8_t first_byte(std::uint8_t address, Direction direction) {
  return static_cast<std::uint8_t>(address << 1 | static_cast<int>(direction));
}

// Every chip on the bus hears the byte. The one that finds its own address pulls the wire low.
bool somebody_pulls_low(std::uint8_t byte, const std::vector<std::uint8_t>& chips) {
  for (const std::uint8_t own_address : chips) {
    if (own_address == byte >> 1) return true;
  }
  return false;
}

void call(std::uint8_t address, Direction direction, const std::vector<std::uint8_t>& chips) {
  const std::uint8_t byte = first_byte(address, direction);
  std::cout << "0x" << std::hex << int{address} << (direction == Direction::Read ? " read    " : " write   ");
  for (int place = 7; place >= 0; --place) {
    if (place == 0) std::cout << ' ';   // set the direction bit apart
    std::cout << ((byte >> place) & 1);
  }
  std::cout << "   0x" << int{byte} << std::dec << "   "
            << (somebody_pulls_low(byte, chips) ? "0, a chip answers" : "1, nobody there") << "\n";
}

int main() {
  const std::vector<std::uint8_t> breadboard{0x48};   // our only I2C chip
  std::cout << "call         bits        byte   9th tick\n";
  call(0x48, Direction::Write, breadboard);
  call(0x48, Direction::Read, breadboard);
  call(0x49, Direction::Write, breadboard);
}
```

- `address << 1 | direction` moves the seven bits up and puts the direction into the free place.
- `enum class Direction { Write = 0, Read = 1 }` gives the two values the numbers that I2C uses. A `static_cast<int>` gets the number out again, because an `enum class` never turns into a number by itself.
- `own_address == byte >> 1` is what each chip does in hardware: drop the direction, compare the rest. The shift comes before the comparison.
- `somebody_pulls_low` is the rule from lesson 1. If the loop finds nobody, no hand is on the wire.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m05/address_byte
call         bits        byte   9th tick
0x48 write   1001000 0   0x90   0, a chip answers
0x48 read    1001000 1   0x91   0, a chip answers
0x49 write   1001001 0   0x92   1, nobody there
```

The last line calls an address where nobody lives. No error message travels over the wire. The silence *is* the message.

> **On the bench:** Wire nothing yet. Take your breakout board and find six labels: `V+` (some boards print `VCC` or `3V3`), `GND`, `SDA`, `SCL`, `ADD0` and `ALT` (or `ALERT`). The first four are power and bus. `ADD0` chooses the address by what it is joined to: GND gives `0x48`, V+ `0x49`, SDA `0x4a`, SCL `0x4b`. On most breakouts the maker has already joined it to one of them, on the board itself. Find that line in the description of yours. We need `0x48`, and lesson 3 says what to do if you read something else, or nothing. `ALT` is an alarm output that we don't use.

## Check yourself

1. Which byte does the Pi send before it reads from a chip at `0x76`?

<details><summary>Answer</summary><code>0x76</code> is <code>111 0110</code>. With a 1 behind it, that is <code>1110 1101</code>, or <code>0xed</code>.</details>

2. A library's example uses `0x92` and `0x93` for a TMP102. Which address do you give to Linux, and is it our chip?

<details><summary>Answer</summary><code>0x92 &gt;&gt; 1</code> is <code>0x49</code>. The two numbers are the write byte and the read byte of the same chip. It isn't our address: on that board, <code>ADD0</code> is joined to <code>V+</code>.</details>

3. In the ninth tick, SDA is high. Did the chip send a 1?

<details><summary>Answer</summary>Nobody pulled, and that is all the Pi can see. After an address it means that no chip with this number is listening.</details>

## Recap

- A call is a start, seven address bits, one direction bit and one bit for the answer.
- After the address, the chip that is meant pulls the ninth bit low. If it stays high there, nobody is home. After a data byte, the ninth bit belongs to whoever received that byte.
- Linux wants the 7-bit address, `0x48`. `0x90` and `0x91` include the direction.

You know what a call looks like. In the next lesson you give the Pi somebody to call.
