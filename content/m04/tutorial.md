# Tutorial: a report reader with lamps

In the lessons you decoded the porch report with a pencil. Now you write the program that does it, one step at a time. You type hex bytes on the command line. The program shows their bits, decodes the report, sets your three LEDs to the lamp value, and prints the next report as bytes.

You need the Pi, the breadboard from module 03 as it is, and your sheet from the lessons. There is nothing new to wire.

> **Safety:** Before you start, compare the circuit with module 03: red on GPIO17, yellow on GPIO27, green on GPIO22, each with its 330 Ω resistor. If you have to move a wire, shut the Pi down with `sudo poweroff` and unplug it first.

**No breadboard at hand?** Put `NK_SIM=1` in front of the command, as in `NK_SIM=1 ~/my_report count`. The LEDs then become lines of text such as `[red] ON`.

The format, once more:

```text
 byte   0      1    2      3        4    5
      +------+-----------+--------+------------+
      | node | report no.| status | temperature|
      +------+-----------+--------+------------+
        u8     u16          u8      signed 16 bit,
               big-endian           hundredths of a
                                    degree, big-endian

 status: bit 7 alarm | bits 6-3 retries | bits 2-0 lamps
```

The "u8" and "u16" are short for unsigned 8 bits and unsigned 16 bits.

Work in your own file, `~/my_report.cpp`. The finished version is in `m04-bytes/tutorial/read_report.cpp`, if you get lost. Compile with this command every time, from the course folder:

```text
pi@sentinel:~/course/code $ g++ -std=c++20 -Wall -Wextra -Wpedantic -g \
    -Inetkit/include ~/my_report.cpp -o ~/my_report
```

`-Inetkit/include` lets the program find the finished `nk/gpio.hpp`, the header you wrote in module 03.

## Step 1: Hex text becomes bytes

**Goal.** Turn the argument `2c` into the number 44.

Mind the difference: `2c` on the command line is two *characters*, `'2'` and `'c'`. Their codes are `0x32` and `0x63`. You want one byte with the value `0x2c`.

Start the file with everything it will include by the end:

```cpp
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <memory>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "nk/gpio.hpp"
```

Then the conversion:

```cpp
unsigned hex_digit(char c) {
  if (c >= '0' && c <= '9') return static_cast<unsigned>(c - '0');
  if (c >= 'a' && c <= 'f') return static_cast<unsigned>(c - 'a' + 10);
  if (c >= 'A' && c <= 'F') return static_cast<unsigned>(c - 'A' + 10);
  throw std::invalid_argument(std::string("not a hex digit: ") + c);
}

std::uint8_t hex_byte(std::string_view text) {
  if (text.size() != 2) throw std::invalid_argument("write every byte as two hex digits, like 07");
  return static_cast<std::uint8_t>(hex_digit(text[0]) << 4 | hex_digit(text[1]));
}
```

And the program itself. `main` stays like this until the end; all changes go into `run`.

```cpp
int run(int argc, char** argv) {
  std::vector<std::uint8_t> bytes;
  for (int i = 1; i < argc; ++i) bytes.push_back(hex_byte(argv[i]));
  for (const std::uint8_t b : bytes) std::cout << int{b} << "\n";
  return 0;
}
```

```cpp
int main(int argc, char** argv) {
  try {
    return run(argc, argv);
  } catch (const std::exception& problem) {
    std::cerr << "error: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it.**

```text
pi@sentinel:~/course/code $ ~/my_report 07 01 2c 8d ff 38
7
1
44
141
255
56
pi@sentinel:~/course/code $ ~/my_report 7 01
error: write every byte as two hex digits, like 07
```

**Why.** ASCII gives the digits neighbouring codes, so `c - '0'` is the value of a digit character. The letters `a` to `f` are neighbours too, but they start at 10. `high << 4 | low` puts one nibble on top of the other. It is the "left digit × 16 plus right digit" from lesson 1.

The function insists on two digits. Accepting `7` would be friendlier, but a missing digit usually means that somebody lost one, and it is better to say so.

## Step 2: See the bits

**Goal.** Print each byte as position, hex and binary.

Add this below `hex_byte`:

```cpp
std::string bits(std::uint8_t value) {
  std::string text;
  for (int place = 7; place >= 0; --place) {
    text += ((value >> place) & 1) != 0 ? '1' : '0';
    if (place == 4) text += ' ';
  }
  return text;
}

void print_bytes(std::span<const std::uint8_t> bytes) {
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    std::cout << "  byte " << i << "   " << std::hex << std::setw(2) << std::setfill('0')
              << int{bytes[i]} << std::dec << std::setfill(' ') << "   " << bits(bytes[i]) << "\n";
  }
}
```

In `run`, replace the printing loop with one line:

```cpp
  print_bytes(bytes);
```

**Run it.**

```text
pi@sentinel:~/course/code $ ~/my_report 07 01 2c 8d ff 38
  byte 0   07   0000 0111
  byte 1   01   0000 0001
  byte 2   2c   0010 1100
  byte 3   8d   1000 1101
  byte 4   ff   1111 1111
  byte 5   38   0011 1000
```

Compare this with your sheet, line by line.

**Why.** `(value >> place) & 1` is "shift down, then mask" for a field that is one bit wide. Compare it with `to_binary` in lesson 1, which had to divide and subtract. Also notice `int{bytes[i]}`: without the braces, the byte `07` would not print a 7. It would make the terminal beep.

## Step 3: Three bits on three LEDs

**Goal.** Show the numbers 0 to 7 on the breadboard.

Add this below `print_bytes`:

```cpp
std::unique_ptr<nk::OutputPin> open_led(unsigned line, const std::string& name) {
  const char* sim = std::getenv("NK_SIM");   // null if the variable is not set
  if (sim != nullptr && std::string_view(sim) == "1") {
    return std::make_unique<nk::FakeOutput>(name, true);
  }
  return std::make_unique<nk::GpioOutput>(line);
}

class Lamps {
 public:
  Lamps() : red_(open_led(17, "red")), yellow_(open_led(27, "yellow")), green_(open_led(22, "green")) {}
  ~Lamps() {
    try {
      show(0);   // leave the breadboard dark
    } catch (const std::exception&) {
      // a destructor must not throw; there is nothing useful left to do here
    }
  }
  Lamps(const Lamps&) = delete;
  Lamps& operator=(const Lamps&) = delete;

  void show(unsigned value) {
    red_->set((value & 0b100) != 0);
    yellow_->set((value & 0b010) != 0);
    green_->set((value & 0b001) != 0);
  }

 private:
  std::unique_ptr<nk::OutputPin> red_, yellow_, green_;
};
```

And put this at the very start of `run`, before the vector:

```cpp
  using namespace std::chrono_literals;

  if (argc == 2 && std::string_view(argv[1]) == "count") {
    Lamps lamps;
    for (unsigned value = 0; value < 8; ++value) {
      std::cout << value << " = " << bits(static_cast<std::uint8_t>(value)) << "\n";
      lamps.show(value);
      std::this_thread::sleep_for(1s);
    }
    return 0;
  }
```

**Run it.** The program holds each number for one second.

```text
pi@sentinel:~/course/code $ ~/my_report count
```

Expected on the Pi: the terminal prints this, and the LEDs count along.

```text
0 = 0000 0000          LEDs: all off
1 = 0000 0001          green
2 = 0000 0010          yellow
3 = 0000 0011          yellow and green
4 = 0000 0100          red
5 = 0000 0101          red and green
6 = 0000 0110          red and yellow
7 = 0000 0111          all three
```

(The right-hand column describes the LEDs. The program doesn't print it.) Green changes at every step, yellow at every second one, and red once. Each place changes half as often as the one to its right.

**Why.** `open_led` is the function from your traffic light in module 03. It returns the abstract `OutputPin`, so `Lamps` doesn't know whether the pins are real.

`Lamps` is RAII from module 02: when it goes out of scope, the breadboard goes dark. Module 03 warned that a pin's state after the program ends is not guaranteed. The destructor therefore switches the LEDs off while the program still owns the pins.

> **Pi 4B limit:** Three output pins make a three-bit display. All three LEDs together draw about 12 mA, well under the board's 50 mA for all pins, so the value 7 is as safe as the value 1.

If a wrong LED lights up, count again with your finger on the GPIO numbers: 4 is GPIO17, 2 is GPIO27, 1 is GPIO22.

## Step 4: Name the fields

**Goal.** Turn six bytes into a report number, flags and a temperature.

Add this below the `Lamps` class:

```cpp
struct Report {
  unsigned node = 0;
  std::uint16_t sequence = 0;
  bool alarm = false;
  unsigned retries = 0;
  unsigned lamps = 0;
  std::int16_t temperature = 0;   // hundredths of a degree Celsius
};

Report decode(std::span<const std::uint8_t> bytes) {
  Report report;
  report.node = bytes[0];
  report.sequence = static_cast<std::uint16_t>(bytes[1] << 8 | bytes[2]);
  report.alarm = (bytes[3] & 0x80) != 0;
  report.retries = (bytes[3] >> 3) & 0x0F;
  report.lamps = bytes[3] & 0x07;
  report.temperature = static_cast<std::int16_t>(bytes[4] << 8 | bytes[5]);
  return report;
}

void print_report(const Report& report) {
  std::cout << "node " << report.node << ", report " << report.sequence << "\n"
            << "alarm " << (report.alarm ? "yes" : "no") << ", retries " << report.retries
            << ", lamps " << report.lamps << "\n"
            << "temperature " << std::fixed << std::setprecision(2) << report.temperature / 100.0
            << " C\n";
}
```

In `run`, after `print_bytes(bytes);`, add:

```cpp
  const Report report = decode(bytes);
  print_report(report);

  Lamps lamps;
  lamps.show(report.lamps);
  std::this_thread::sleep_for(3s);
```

**Run it.**

```text
pi@sentinel:~/course/code $ ~/my_report 07 01 2c 8d ff 38
node 7, report 300
alarm yes, retries 1, lamps 5
temperature -2.00 C
```

The byte listing comes first, as before. Red and green light up for three seconds. Every value should match your sheet.

**Why.** Each line of `decode` is one line of the format description. Look at the temperature. The two bytes are first joined into a 16-bit pattern, and only then read as signed. Try −1.00 °C with the bytes `ff 9c` from lesson 3, and a warm day with `09 29`.

The `Report` struct is fine here. Lesson 4 warned about sending a struct's *memory*. Here the struct holds values, and every field is filled by its own shift.

## Step 5: Send half a message

**Goal.** Break the program, then fix it.

Cut the report off after three bytes:

```text
pi@sentinel:~/course/code $ ~/my_report 07 01 2c
  byte 0   07   0000 0111
  byte 1   01   0000 0001
  byte 2   2c   0010 1100
node 7, report 300
alarm no, retries 11, lamps 4
temperature 12.80 C
```

Your last two lines will probably show other numbers, and they may change from run to run. You have seen the bug if there is **no error message**, and an alarm, a temperature and lamps from bytes that you never sent.

This output is from my run, and it is alarming. The temperature was never sent, yet the program reports a believable 12.80 °C. The code read memory behind the data and called it weather.

Ask AddressSanitizer from module 01 for its opinion. Compile again with `-fsanitize=address,undefined` added, and run the same command:

```text
==26982==ERROR: AddressSanitizer: heap-buffer-overflow …
READ of size 1 at 0x502000000054 thread T0
    #0 … in decode(std::span<unsigned char const, …>) …
```

Now add the check as the first thing in `decode`:

```cpp
  if (bytes.size() != 6) {
    throw std::runtime_error("a report has 6 bytes, this has " + std::to_string(bytes.size()));
  }
```

Compile without the sanitizer again, and **run it**:

```text
pi@sentinel:~/course/code $ ~/my_report 07 01 2c
  byte 0   07   0000 0111
  byte 1   01   0000 0001
  byte 2   2c   0010 1100
error: a report has 6 bytes, this has 3
```

Send one byte too many as well, `07 01 2c 8d ff 38 00`. The program lists all seven bytes, because `print_bytes` runs before `decode`. Then it refuses the report: `a report has 6 bytes, this has 7`.

**Why.** A wrong value that looks right is worse than an error. This format has a fixed size, so one comparison is enough. It is `!=` and not `<`, because a report that is too long is damaged too, and decoding its first six bytes would hide that. A message with a name in it has no fixed size, and then you need a check at every field. That is the problem `ByteReader` solves in the lab.

## Step 6: Answer in bytes

**Goal.** Build the next report from values.

Add this below `print_report`:

```cpp
std::vector<std::uint8_t> encode(const Report& report) {
  const unsigned status = (report.alarm ? 0x80u : 0u) | (report.retries & 0x0F) << 3 |
                          (report.lamps & 0x07);
  const auto temperature = static_cast<std::uint16_t>(report.temperature);
  return {static_cast<std::uint8_t>(report.node),
          static_cast<std::uint8_t>(report.sequence >> 8),
          static_cast<std::uint8_t>(report.sequence),
          static_cast<std::uint8_t>(status),
          static_cast<std::uint8_t>(temperature >> 8),
          static_cast<std::uint8_t>(temperature)};
}
```

In `run`, remove the `const` in front of `Report report`, because you are about to change it. Then add this after the three-second pause:

```cpp
  report.sequence = static_cast<std::uint16_t>(report.sequence + 1);
  report.alarm = false;
  report.retries = 0;
  std::cout << "next report:\n";
  print_bytes(encode(report));
```

**Run it.**

```text
pi@sentinel:~/course/code $ ~/my_report 07 01 2c 8d ff 38
node 7, report 300
alarm yes, retries 1, lamps 5
temperature -2.00 C
next report:
  byte 0   07   0000 0111
  byte 1   01   0000 0001
  byte 2   2d   0010 1101
  byte 3   05   0000 0101
  byte 4   ff   1111 1111
  byte 5   38   0011 1000
```

(The first listing is left out here.) Byte 2 went up by one, and the alarm and the retries are gone from byte 3. The lamps are still 5.

**Why.** `encode` is `decode` backwards: mask, shift up, combine. The temperature is turned into its unsigned pattern first, and then cut into two bytes.

Now test the edge. Which report comes after number 65535? Work it out on paper, then run it:

```text
pi@sentinel:~/course/code $ ~/my_report 03 ff ff 02 09 29
node 3, report 65535
alarm no, retries 0, lamps 2
temperature 23.45 C
next report:
  byte 0   03   0000 0011
  byte 1   00   0000 0000
  byte 2   00   0000 0000
  byte 3   02   0000 0010
  byte 4   09   0000 1001
  byte 5   29   0010 1001
```

A 16-bit counter starts again at 0, like the counter wheels in lesson 3. Whoever receives these reports has to know that.

## What you have

You have a working decoder and encoder for a real binary format, with a display. Look at how the code is built, because the lab changes exactly this:

- `decode` uses fixed positions: `bytes[4]`, `bytes[5]`. Insert one field in the middle, and every number after it must change.
- `encode` repeats the same cast and shift for each two-byte field.
- The length check knows the size of this one message only.

In the lab you write a reader and a writer that remember the position for you, check every step, and work for every message format in the rest of the course.
