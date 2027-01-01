# Tutorial: a report reader with lamps

In the lessons you decoded the porch report with a pencil. Now you write the program that does it. You type the bytes on the command line. The program shows their bits, decodes the report, puts the lamps field on your three LEDs, and builds the next report. In step 5 you catch it telling lies.

You need the Pi with the circuit from module 03, as it is, and your sheet. There is nothing new to wire.

> **Safety:** Compare before you start: red on GPIO17 (pin 11), yellow on GPIO27 (pin 13), green on GPIO22 (pin 15), each behind its 330 Ω resistor, ground rail on pin 14. If you have to move a wire, `sudo poweroff` and unplug first.

**No breadboard at hand?** Put `NK_SIM=1` in front of the program, as in `NK_SIM=1 ./read_report count`. The LEDs then become lines such as `[red] ON`. Only changes are printed: an LED without a new line stays as it was. Do the same on any computer that is not this Pi.

The format once more:

```text
 byte   0      1    2      3        4    5
      +------+-----------+--------+-------------+
      | node | report no.| status | temperature |
      +------+-----------+--------+-------------+
       8 bits  16 bits     8 bits   16 bits, signed,
               big-endian           big-endian,
                                    hundredths of °C

 status: bit 7 alarm | bits 6-3 retries | bits 2-0 lamps
```

Work in your own file:

```text
pi@sentinel:~ $ mkdir -p ~/bench
pi@sentinel:~ $ cd ~/bench
pi@sentinel:~/bench $ nano read_report.cpp
```

After **every** change, save and compile again with this command. It should print nothing:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -g -I ~/course/code/netkit/include read_report.cpp -o read_report
```

If the program behaves as before your change, you left this out. The finished version is `~/course/code/m04-bytes/tutorial/read_report.cpp`, in case you get lost.

## Step 1: Hex text becomes bytes

**Goal.** Turn the argument `2c` into the number 44.

Mind the difference: `2c` on the command line is two *characters*, `'2'` and `'c'`, the bytes `32 63`. You want one byte with the value `0x2c`.

Start with everything that the file will include by the end:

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
  if (text.size() != 2) throw std::invalid_argument("write each byte as two hex digits, like 07");
  return static_cast<std::uint8_t>(hex_digit(text[0]) << 4 | hex_digit(text[1]));
}
```

And the program itself:

```cpp
int run(int argc, char** argv) {
  std::vector<std::uint8_t> bytes;
  for (int i = 1; i < argc; ++i) bytes.push_back(hex_byte(argv[i]));
  for (const std::uint8_t b : bytes) std::cout << int{b} << "\n";
  return 0;
}

int main(int argc, char** argv) {
  try {
    const int result = run(argc, argv);
    std::cout << std::flush;
    if (!std::cout) throw std::runtime_error("cannot write to standard output");
    return result;
  } catch (const std::exception& problem) {
    std::cerr << "read_report: " << problem.what() << "\n";
    return 1;
  }
}
```

`main` stays like this until the end. All later changes go into `run`, or above it. The two lines after `run` are the question from module 01: did the output really get out? Without them, a full disk would end with exit code 0.

**Run it.**

```text
pi@sentinel:~/bench $ ./read_report 07 01 2c 8d ff 38
7
1
44
141
255
56
pi@sentinel:~/bench $ ./read_report 7 01
read_report: write each byte as two hex digits, like 07
```

**Why.** The digits are neighbours in ASCII (lesson 9), so `c - '0'` is the value of a digit. The letters `a` to `f` are neighbours too, and start at 10. `high << 4 | low` puts one nibble above the other: the "left digit times 16, plus the right one" of lesson 1.

The function insists on two digits. Accepting `7` would be friendlier. But a missing digit usually means that somebody lost one, and it is better to say so. The exception is a `std::invalid_argument`: whoever typed the command made the mistake.

## Step 2: See the bits

**Goal.** Print each byte with its position, in hex and in binary. Add below `hex_byte`:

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

In `run`, replace the `for` line that prints (the second one) with this:

```cpp
  print_bytes(bytes);
```

**Run it.**

```text
pi@sentinel:~/bench $ ./read_report 07 01 2c 8d ff 38
  byte 0   07   0000 0111
  byte 1   01   0000 0001
  byte 2   2c   0010 1100
  byte 3   8d   1000 1101
  byte 4   ff   1111 1111
  byte 5   38   0011 1000
```

Compare it with your sheet, line by line.

**Why.** `(value >> place) & 1` is "shift down, then mask" for a field that is one bit wide. The braces in `int{bytes[i]}` are needed: without them, the byte `07` would not print a 7. It would make the terminal beep.

## Step 3: Three bits on three LEDs

**Goal.** Count from 0 to 7 on the breadboard. Add below `print_bytes`:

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
      off();   // also when an exception ends the program early
    } catch (const std::exception&) {
      // a destructor must not throw, and off() has tried all three
    }
  }
  Lamps(const Lamps&) = delete;
  Lamps& operator=(const Lamps&) = delete;

  void show(unsigned value) {
    red_->set((value & 0b100) != 0);
    yellow_->set((value & 0b010) != 0);
    green_->set((value & 0b001) != 0);
  }

  // If one LED fails, the others still get their request. Only then is the failure reported.
  void off() {
    std::string problem;
    for (nk::OutputPin* led : {red_.get(), yellow_.get(), green_.get()}) {
      try {
        led->set(false);
      } catch (const std::exception& e) {
        problem += std::string(problem.empty() ? "" : "; ") + e.what();
      }
    }
    if (!problem.empty()) throw std::runtime_error("cannot switch off: " + problem);
  }

 private:
  std::unique_ptr<nk::OutputPin> red_, yellow_, green_;
};
```

And put this at the very beginning of `run`, above the vector:

```cpp
  using namespace std::chrono_literals;

  if (argc == 2 && std::string_view(argv[1]) == "count") {
    Lamps lamps;
    for (unsigned value = 0; value < 8; ++value) {
      std::cout << value << " = " << bits(static_cast<std::uint8_t>(value)) << std::endl;
      lamps.show(value);
      std::this_thread::sleep_for(1s);
    }
    lamps.off();
    return 0;
  }
```

**Run it** with `./read_report count`. Expected on the Pi: the terminal prints the left half of this, one line per second, and the LEDs do what the right half says.

```text
0 = 0000 0000          all off
1 = 0000 0001          green
2 = 0000 0010          yellow
3 = 0000 0011          yellow and green
4 = 0000 0100          red
5 = 0000 0101          red and green
6 = 0000 0110          red and yellow
7 = 0000 0111          all three
```

Green changes at every step, yellow at every second one, and red only once. Each place changes half as often as the one to its right. At the end the program switches all three off.

**Why.** `0b100` is a number written in binary, the third spelling that C++ knows beside `4` and `0x4`. Here it shows the three switches best.

`open_led` is the function from the crossing in module 03. `Lamps` doesn't know whether its pins are real. It is an owner, as in module 02, and a `GpioOutput` doesn't switch its LED off by itself. So `Lamps` does it, in two places:

- **`run` calls `off()`** when all went well. If an LED can't be switched off, `off()` still asks the other two, and then throws. You get a message and exit code 1.
- **The destructor calls `off()` again.** It is there for the case that an exception ends `run` early. It must not throw, so it can only try.

Both happen while the pins are still ours. What a pin does after the program has given it back is up to the kernel, as you know from module 03. (If you stop the program with Ctrl-C, no destructor runs, and an LED may stay lit. `gpioset -c gpiochip0 -t 0 17=0 27=0 22=0` helps.)

> **Pi 4B limit:** Three output pins make a display for three bits. With all three LEDs on, the pins give about 11 mA together, of the 50 that they may. That is why the lamps field of our format has exactly three bits, and why the value 7 needs no special care.

If the wrong LED lights up, count again: 4 is GPIO17, 2 is GPIO27, 1 is GPIO22.

## Step 4: Name the fields

**Goal.** Turn six bytes into a report number, flags and a temperature. Add below the class `Lamps`:

```cpp
struct Report {
  unsigned node = 0;
  std::uint16_t number = 0;
  bool alarm = false;
  unsigned retries = 0;
  unsigned lamps = 0;
  std::int16_t temperature = 0;   // hundredths of a degree Celsius
};

Report decode(std::span<const std::uint8_t> bytes) {
  Report report;
  report.node = bytes[0];
  report.number = static_cast<std::uint16_t>(bytes[1] << 8 | bytes[2]);
  report.alarm = (bytes[3] & 0x80) != 0;
  report.retries = (bytes[3] >> 3) & 0x0F;
  report.lamps = bytes[3] & 0x07;
  report.temperature = static_cast<std::int16_t>(bytes[4] << 8 | bytes[5]);
  return report;
}

void print_report(const Report& report) {
  std::cout << "node " << report.node << ", report " << report.number << "\n"
            << "alarm " << (report.alarm ? "yes" : "no") << ", retries " << report.retries
            << ", lamps " << report.lamps << "\n"
            << "temperature " << std::fixed << std::setprecision(2) << report.temperature / 100.0
            << " C\n";
}
```

In `run`, below `print_bytes(bytes);`, add:

```cpp

  Report report = decode(bytes);
  print_report(report);

  Lamps lamps;
  lamps.show(report.lamps);
  std::this_thread::sleep_for(3s);
  lamps.off();
```

**Run it** with a whole report again. After the list of bytes, the program prints the lines below, and red and green are lit for three seconds:

```text
pi@sentinel:~/bench $ ./read_report 07 01 2c 8d ff 38
…
node 7, report 300
alarm yes, retries 1, lamps 5
temperature -2.00 C
```

Each value should match your sheet. Then change the last two bytes. `09 29` is a warm day, 23.45 °C. For −1.00 °C, use the two bytes that you worked out in lesson 5. (They were `ff 9c`.)

**Why.** Each line of `decode` is one line of the format. In the last one, the two bytes are first joined to one pattern of 16 bits, and only then read as signed.

A struct is right here. Lesson 8 warned about sending a struct's *memory*. This one holds values, and each field is filled by its own shift.

## Step 5: Send half a report

**Goal.** Catch the program telling lies, and stop it.

**Read this before you run it.** The next command makes the program do something that C++ forbids, and we do it on purpose. `decode` reads six bytes and will get only three. That is undefined behaviour (module 01): nobody can promise what happens. So keep the real pins out of it, and write `NK_SIM=1` in front of every command of this step.

Cut the report off after three bytes. This is **one possible** result, the one we got. Yours may show other values, or the program may crash:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./read_report 07 01 2c
  byte 0   07   0000 0111
  byte 1   01   0000 0001
  byte 2   2c   0010 1100
node 7, report 300
alarm no, retries 0, lamps 5
temperature 0.00 C
[red] ON
[green] ON
[red] off
[green] off
```

There is **no error message**. "Alarm no", "lamps 5" and "0.00 C" come from bytes that you never sent. On the breadboard, red and green would have lit up for it. The program has read memory behind the data, and called it weather. 0.00 °C is a temperature that you would believe.

Which read is the first wrong one? The span has three elements, at the positions 0, 1 and 2. So it is `bytes[3]`, the status, and after it `bytes[4]` and `bytes[5]`. Now see what a tool finds. Ask Valgrind, as in module 01:

```text
pi@sentinel:~/bench $ NK_SIM=1 valgrind -q ./read_report 07 01 2c
…
==2890816== Invalid read of size 1
==2890816==    at 0x10BFD4: decode(…) (read_report.cpp:105)
==2890816==    by 0x10C3A7: run(int, char**) (read_report.cpp:134)
==2890816==    by 0x10C46F: main (read_report.cpp:146)
==2890816==  Address 0x4de3124 is 0 bytes after a block of
             size 4 alloc'd
…
```

(Shortened. The line numbers are ours.) An invalid read in `decode`, right behind the vector's block of memory. That is `bytes[4]`, and a second message follows for `bytes[5]`.

Why no such message for `bytes[3]`? Valgrind knows nothing about your span. It watches blocks of memory, and the vector had asked for a block of four bytes, one more than it uses. **Reserved room is not data.** `bytes[3]` is as forbidden as the other two, although Valgrind lets the read pass. It only notices later that nobody ever wrote that byte: `Conditional jump or move depends on uninitialised value(s)`.

GCC's library can check the index itself, if you ask for it. Compile once more with `-D_GLIBCXX_ASSERTIONS` added to the command, and run the same three bytes. Now the program stops at the first wrong read, `bytes[3]`:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./read_report 07 01 2c
…span:286: …
  Assertion '__idx < size()' failed.
```

(Shortened too.) A tool that says nothing about a line has not declared it correct. The rule is the span's size, and the cure is to check it yourself.

Now add the check, as the first thing in `decode`:

```cpp
  if (bytes.size() != 6) {
    throw std::runtime_error("a report has 6 bytes, this has " + std::to_string(bytes.size()));
  }
```

Compile with the usual command, and **run it** again:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./read_report 07 01 2c
  byte 0   07   0000 0111
  byte 1   01   0000 0001
  byte 2   2c   0010 1100
read_report: a report has 6 bytes, this has 3
```

Send one byte too many as well, `NK_SIM=1 ./read_report 07 01 2c 8d ff 38 00`. All seven are listed, because `print_bytes` runs before `decode`. Then the report is refused: `a report has 6 bytes, this has 7`.

**Why.** A wrong value that looks right is worse than an error. This format has a fixed size, so a single comparison is enough. It is `!=` and not `<`, because a report that is too long is damaged too, and decoding its first six bytes would hide that.

A report with a name in it has no fixed size. Then you need a check at every field, as in lesson 10. That is the job of `ByteReader`, in the lab.

## Step 6: Answer in bytes

**Goal.** Build the next report from values. Add below `print_report`:

```cpp
std::vector<std::uint8_t> encode(const Report& report) {
  const unsigned status = (report.alarm ? 0x80u : 0u) | (report.retries & 0x0F) << 3 |
                          (report.lamps & 0x07);
  const auto temperature = static_cast<std::uint16_t>(report.temperature);
  return {static_cast<std::uint8_t>(report.node),
          static_cast<std::uint8_t>(report.number >> 8),
          static_cast<std::uint8_t>(report.number),
          static_cast<std::uint8_t>(status),
          static_cast<std::uint8_t>(temperature >> 8),
          static_cast<std::uint8_t>(temperature)};
}
```

In `run`, below `lamps.off();` at the end, add:

```cpp

  report.number = static_cast<std::uint16_t>(report.number + 1);
  report.alarm = false;
  report.retries = 0;
  std::cout << "next report:\n";
  print_bytes(encode(report));
```

**Run it** with the whole report, all six bytes. The end of the output:

```text
pi@sentinel:~/bench $ ./read_report 07 01 2c 8d ff 38
…
next report:
  byte 0   07   0000 0111
  byte 1   01   0000 0001
  byte 2   2d   0010 1101
  byte 3   05   0000 0101
  byte 4   ff   1111 1111
  byte 5   38   0011 1000
```

Byte 2 went up by one. The alarm and the retries are gone from byte 3, and the lamps are still 5.

**Why.** `encode` is `decode` backwards: mask, shift up, join. The temperature becomes its unsigned pattern first, and is then cut into two bytes.

Now the edge. Which report comes after number 65,535? Work it out on paper, and then run it:

```text
pi@sentinel:~/bench $ ./read_report 03 ff ff 02 09 29
…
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

A 16-bit counter starts again at 0, like the wheels in lesson 5. Whoever receives these reports has to know that, or will one day take the newest report for a very old one.

## What you built

- A decoder and an encoder for a real binary format, with a display of three bits.
- A program that refuses what is too short or too long, because you have seen what it says otherwise.

Look at how it is built, because the lab changes exactly this:

- `decode` uses fixed positions, `bytes[4]` and `bytes[5]`. Insert one field in the middle, and every number after it changes.
- `encode` repeats the same two casts for each field of 16 bits.
- The check knows the size of this one message, and no other.

In the lab you write a reader and a writer that keep track of the position for you, check every step, and work for every format in the rest of the course. It starts in the course folder:

```sh
cd ~/course/code
```
