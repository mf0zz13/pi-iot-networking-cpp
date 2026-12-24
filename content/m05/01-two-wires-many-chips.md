# Two wires, many chips: the I2C bus

**Where we are.** In module 03 one pin did one job: GPIO17 is the red LED, GPIO23 is the button. In module 04 you turned bytes into numbers. A temperature is a number, but a GPIO pin only knows on and off. This lesson shows how two pins can carry whole bytes, and how the Pi talks to a chip that has its own mind.

## Why the Pi needs help with temperature

An obvious idea is a part whose voltage rises with the temperature. Such parts exist, and they are cheap. The Pi cannot use them.

> **Pi 4B limit:** The Pi 4B has no analog inputs. A pin reads "low" or "high" and nothing in between, so it cannot measure 1.7 volts. Whatever measures the room must hand the Pi a finished number.

That is what the **TMP102** does. It is a chip smaller than a grain of rice that measures its own temperature, turns it into a 12-bit number, and waits until somebody asks. It comes on a small **breakout board**, a carrier with pins that fit a breadboard.

The asking happens over **I2C** (say "eye-squared-see" or "eye-two-see").

> **Key term — I2C:** a way for one controller, here the Pi, to exchange bytes with several chips over two shared wires. A set of shared wires like this is called a **bus**.

## A corridor with numbered doors

Picture a corridor with many doors, each with a number. You stand in the corridor and call out: "Forty-eight?" Everybody hears you. Only the person behind door 48 says "Yes". Then you talk to that person, and the others stay quiet. Nobody behind a door ever starts a conversation.

On the bus, the caller is the Pi and the door numbers are **addresses**. Each I2C chip has a 7-bit address, set by its maker. Our TMP102 has the address `0x48`. Seven bits allow 128 addresses, and a few are reserved, so two wires serve about a hundred chips. We use one.

## The two wires

| Wire | Name means | On the Pi | Who drives it |
|---|---|---|---|
| **SCL** | serial clock | GPIO3, pin 5 | the Pi sets the beat |
| **SDA** | serial data | GPIO2, pin 3 | whoever is talking at the moment |

A bit is a level on SDA. The receiver looks at SDA while SCL is high. While SCL is low, the sender may change SDA for the next bit. So both sides know exactly when a bit is valid, and nobody has to agree on a speed in advance. The Pi's bus runs at 100,000 bits per second unless you change it. That is slow for a computer and plenty for a thermometer.

Now the electrical trick. Two chips must never fight over a wire, one pushing it up to 3.3 V while the other pulls it down to 0 V. That would be a short circuit through both. I2C forbids pushing. **A chip may only pull a wire low, or let go of it.** When everybody lets go, a resistor to 3.3 V brings the wire back up. Datasheets call such an output **open-drain**.

You know that resistor. It is the pull-up from module 03, the one that holds the button's pin high until you press. On this bus every chip is a button.

```text
 3.3 V --+--------+
        [R]      [R]          pull-ups
         |        |
 SDA ----+--------|----+--------+------
                  |    |        |
 SCL -------------+----|--+-----|--+---
                       |  |     |  |
                      [ Pi ]  [TMP102]

 all let go        -> wire is high  -> 1
 anyone pulls low  -> wire is low   -> 0
```

Because of the pull-ups, a wire that nobody drives reads as 1. Remember that. It explains a strange value later in this module.

> **Pi 4B limit:** You need no resistors for this, because the board already has 1.8 kΩ pull-ups to 3.3 V on GPIO2 and GPIO3, and on no other pins. That is why the sensor goes on exactly these two pins. Many breakouts add their own, often 4.7 kΩ. Side by side the two make about 1.3 kΩ, and pulling the wire low then takes 3.3 V ÷ 1.3 kΩ ≈ 2.5 mA. The chip may sink up to 3 mA, so this fits. A pile of breakouts, each with its own pull-ups, would not.

## The first nine ticks

Every conversation opens the same way. The Pi pulls SDA low while SCL is high. That never happens inside a byte, so it is a signal of its own, called **start**. Then come eight bits, most significant first:

```text
 tick   1  2  3  4  5  6  7   8    9
       +--------------------+----+-----+
 SDA   | address, 7 bits    | rw | ack |
       +--------------------+----+-----+
 from   Pi                   Pi   chip

 rw = 0  the Pi will write     rw = 1  the Pi will read
```

For the ninth tick the Pi lets go of SDA and listens. A chip that recognised its address pulls SDA low. If nobody does, the pull-up keeps it high, and the Pi knows that nobody is there.

> **Key term — acknowledge (ACK):** the ninth bit after each byte. Low means "received". High is a **NACK**: nobody answered, or the receiver wants no more.

This one bit is why I2C is pleasant to work with. With an LED you can't tell from software whether it is connected. With an I2C chip you can ask. In this module you turn the missing answer into a C++ exception.

After the first byte the data follows, one byte and one ACK at a time. At the end the Pi lets SDA rise while SCL is high. That is **stop**, and the bus is free.

> **Common mistake:** Counting the direction bit as part of the address. Address `0x48` with a 0 behind it is the byte `0x90`, and with a 1 behind it `0x91`. Some web pages and libraries call those two numbers the "8-bit addresses". Linux always wants the 7-bit one: `0x48`.

**On paper.** `0x48` is `100 1000` in seven bits. Write a 1 behind it, regroup the eight bits into nibbles, and convert them to hex. Do you get `0x91`?

## See it in C++

Nothing is wired yet, so this program plays the wire in software. It builds the first byte with the shift from module 04, and then applies the bus rule: high, unless somebody pulls.

```cpp
// Lesson 1 — the first nine clock ticks of an I2C message: seven address bits, one direction
// bit, and the tick in which a chip can say "that's me".
#include <cstdint>
#include <iostream>
#include <vector>

enum class Direction { Write = 0, Read = 1 };

std::uint8_t first_byte(std::uint8_t address, Direction direction) {
  return static_cast<std::uint8_t>(address << 1 | static_cast<int>(direction));
}

// The wire is high unless at least one chip pulls it to ground.
bool wire_is_high(const std::vector<bool>& pulls_low) {
  for (const bool pulls : pulls_low) {
    if (pulls) return false;
  }
  return true;
}

void call(std::uint8_t address, Direction direction, const std::vector<std::uint8_t>& chips) {
  const std::uint8_t byte = first_byte(address, direction);
  std::cout << "0x" << std::hex << int{address} << (direction == Direction::Read ? " read    " : " write   ");
  for (int place = 7; place >= 0; --place) {
    if (place == 0) std::cout << ' ';   // set the direction bit apart
    std::cout << ((byte >> place) & 1);
  }
  std::cout << "   0x" << int{byte} << std::dec << "   ";

  // Ninth tick: the Pi lets go of the data wire. Every chip compares the address with its own.
  std::vector<bool> pulls_low;
  for (const std::uint8_t chip : chips) pulls_low.push_back(chip == (byte >> 1));
  std::cout << (wire_is_high(pulls_low) ? "high: nobody there" : "low: a chip answers") << "\n";
}

int main() {
  const std::vector<std::uint8_t> breadboard = {0x48};   // our only I2C chip
  std::cout << "call         bits        byte   9th tick\n";
  call(0x48, Direction::Write, breadboard);
  call(0x48, Direction::Read, breadboard);
  call(0x49, Direction::Write, breadboard);
}
```

- **`address << 1 | direction`** moves the seven bits up by one and puts the direction bit into the free place.
- **`wire_is_high`** is the electrical rule in code. One chip that pulls low is enough. The number of chips that let go does not matter.
- **`byte >> 1`** is what each chip does in hardware: drop the direction bit and compare the rest with its own address.
- **`enum class Direction`** gives names to the two values, so the calls in `main` say `Read` and `Write` and not 1 and 0.

## Run it

Build the module's programs once. All demos of this module end up in `build/m05`.

```text
pi@sentinel:~/course/code $ cmake -S m05-i2c-sensor -B build/m05
pi@sentinel:~/course/code $ cmake --build build/m05 -j2
pi@sentinel:~/course/code $ ./build/m05/address_byte
call         bits        byte   9th tick
0x48 write   1001000 0   0x90   low: a chip answers
0x48 read    1001000 1   0x91   low: a chip answers
0x49 write   1001001 0   0x92   high: nobody there
```

The last line is a call to an address where no chip lives. No error message travels over the wire. The silence *is* the message.

> **On the bench:** Leave the power on and wire nothing yet. Look at your breakout board and find six labels: `V+` (some boards print `VCC`), `GND`, `SDA`, `SCL`, `ADD0` and `ALT`. The first four are the bus and the power. `ADD0` chooses between four addresses, and most boards connect it to GND for you, which means `0x48`. `ALT` is an alarm output that we don't use.

## Check yourself

1. Three chips share the bus. Two let go of SDA and one pulls it low. What does the Pi read?

<details><summary>Answer</summary>0. One chip that pulls is enough. The wire is high only if everybody lets go.</details>

2. Why does the TMP102 go on GPIO2 and GPIO3, and not on two other free pins?

<details><summary>Answer</summary>The Pi's I2C hardware for this bus is connected to these pins, and the board has the pull-up resistors there. The course needs no extra parts.</details>

3. A library's example uses the address <code>0x90</code> for a TMP102. What address do you give to Linux?

<details><summary>Answer</summary><code>0x48</code>. The example counted the direction bit. <code>0x90 &gt;&gt; 1</code> is <code>0x48</code>.</details>

## Recap

- I2C carries bytes over two shared wires. The Pi leads, and chips answer to their 7-bit address.
- Chips only pull low or let go, and pull-up resistors do the rest. An idle wire reads as 1.
- The ninth tick tells the Pi whether anybody answered.

Now the real thing: in the next lesson the sensor goes on the breadboard, and you call its address for the first time.
