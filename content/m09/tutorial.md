# Tutorial: light patterns over the network

You are going to design a small protocol and build the device that speaks it. Somebody sends a pattern of light as a few bytes, and your three LEDs play it. The protocol isn't SNP. It is smaller, so that you can practise in one sitting what the lab needs: encode, decode from pieces, and refuse nonsense.

You need:

- The breadboard from module 05, with nothing new to wire, and no `sudo`: your user is in the groups `gpio` and `i2c`. `open_bench()` opens the whole board, the three LEDs, the button and the sensor, although this program needs only the LEDs. If no TMP102 answers, it says so and goes on without it.
- Two SSH windows, A for the device and B for the sender. B needs only `printf` and `nc`, so any folder will do there.

> **Safety:** Compare before you start: red on GPIO17 (pin 11), yellow on GPIO27 (pin 13), green on GPIO22 (pin 15), each behind its 330 Ω resistor, ground rail on pin 14. If you have to move a wire, `sudo poweroff` and unplug first.

**No breadboard at hand?** Put `NK_SIM=1` in front of the program, as in `NK_SIM=1 ./blink_node play`. The LEDs then become lines such as `[red] ON`. The outputs below were made that way. On your board you don't get those lines, because you have the LEDs.

Work in your own file:

```text
pi@sentinel:~ $ mkdir -p ~/bench
pi@sentinel:~ $ cd ~/bench
pi@sentinel:~/bench $ nano blink_node.cpp
```

After **every** change, save and compile with this command. It should print nothing:

```sh
g++ -std=c++20 -Wall -Wextra -Wpedantic -g -I ~/course/code/netkit/include blink_node.cpp -o blink_node
```

The finished version is `~/course/code/m09-framing/tutorial/blink_node.cpp`, in case you get lost.

## Step 1: Design it on paper

**Goal.** A format, before there is any code.

A pattern is a list of steps. A step says which lights are on, and for how long. Three lights fit into three bits (module 04), and the time can be a small number of ticks, 50 ms each:

```text
 frame:  | count | step 1         | step 2         | ...
         |  u8   | lights | ticks | lights | ticks |

 lights: bit 0 = red, bit 1 = yellow, bit 2 = green
```

The first byte is a length in front (lesson 5). It counts steps, and not bytes, so `count * 2` bytes follow it. Write down one example with a pencil: red for half a second, then green for half a second.

**What you should have.** `02 01 0a 04 0a`: two steps, red (1) for ten ticks, green (4) for ten ticks.

**Why no magic and no version?** To keep it small. In step 7 you see what that costs.

## Step 2: Encode

**Goal.** Turn a pattern into bytes, and look at them. The includes are right for all steps:

```cpp
#include <array>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;

constexpr std::size_t max_steps = 16;
constexpr std::uint8_t max_ticks = 40;   // 40 * 50 ms = 2 seconds
constexpr std::uint8_t all_lights = 0b111;

struct Step {
  std::uint8_t lights;
  std::uint8_t ticks;
};
using Pattern = std::vector<Step>;

const Pattern chase{{0b001, 4}, {0b010, 4}, {0b100, 4}, {0b111, 10}, {0b000, 2}};

nk::Bytes encode_pattern(const Pattern& pattern) {
  // A wrong pattern here is a mistake in our own program, and not bad input from outside.
  if (pattern.empty() || pattern.size() > max_steps) throw std::length_error("1 to 16 steps");
  nk::ByteWriter writer;
  writer.u8(static_cast<std::uint8_t>(pattern.size()));
  for (const Step& step : pattern) writer.u8(step.lights).u8(step.ticks);
  return writer.take();
}
```

And a first `main`, which will be replaced later:

```cpp
int main() {
  std::cout << nk::hexdump(encode_pattern(chase));
}
```

**Run it.**

```text
pi@sentinel:~/bench $ ./blink_node
0000  05 01 04 02 04 04 04 07  0a 00 02                 |...........|
```

A count of 5, and then five pairs. Compare two of them with `chase`.

**Why.** Seventeen steps in our own program are our own mistake, so `encode_pattern` throws a `std::length_error`, and not a `ParseError` (lesson 8). It doesn't look at the lights and the ticks. The next steps show who does.

## Step 3: Decode from pieces of any size

**Goal.** Get the pattern back, even if the bytes come one at a time. Put this between `encode_pattern` and `main`:

```cpp
class PatternDecoder {
 public:
  void feed(nk::ByteView data) { table_.insert(table_.end(), data.begin(), data.end()); }

  std::optional<Pattern> next() {
    if (table_.empty()) return std::nullopt;   // not even the count is here
    nk::ByteReader reader(table_);
    const std::size_t count = reader.u8();
    if (reader.remaining() < count * 2) return std::nullopt;   // steps are still on their way

    Pattern pattern;
    for (std::size_t i = 0; i < count; ++i) {
      const std::uint8_t lights = reader.u8();
      const std::uint8_t ticks = reader.u8();
      pattern.push_back({lights, ticks});
    }
    table_.erase(table_.begin(), table_.begin() + static_cast<std::ptrdiff_t>(reader.position()));
    return pattern;
  }

 private:
  nk::Bytes table_;
};
```

And replace `main`:

```cpp
int main() {
  PatternDecoder decoder;
  int fed = 0;
  for (const std::uint8_t byte : encode_pattern(chase)) {
    decoder.feed(nk::ByteView(&byte, 1));
    ++fed;
    while (const auto pattern = decoder.next()) {
      std::cout << "complete after " << fed << " bytes, " << pattern->size() << " steps\n";
    }
  }
}
```

**Run it.**

```text
pi@sentinel:~/bench $ ./blink_node
complete after 11 bytes, 5 steps
```

**Why.** A `ByteReader` reads from the table, and removes nothing. As long as something is missing, we return `nullopt`, and the table is as it was. The next call begins at the count again. Only when the whole frame has been read does `erase` take it off: count and steps together (lesson 9).

`reader.position()` is the number of bytes that have been read. The `static_cast` is there because an iterator wants to be moved by a number with a sign.

`nk::ByteView(&byte, 1)` is a view of exactly one byte. Single bytes are the hardest test for a decoder, and they cost you one loop.

## Step 4: Refuse nonsense

**Goal.** Limits.

What can a length of one byte do? Not much to your memory: 255 steps are 510 bytes. Here the danger is **time**. A frame with 255 steps of 255 ticks keeps your LEDs, and the whole program, busy for 54 minutes. It has 511 bytes, and anybody can send it.

So the format gets limits: 1 to 16 steps, and 1 to 40 ticks. The longest pattern then takes 16 · 2 = 32 seconds. The first check goes right below the line with `count = reader.u8()`:

```cpp
    if (count == 0 || count > max_steps) throw nk::ParseError("count must be 1 to 16");
```

And two more in the loop, above `push_back`:

```cpp
      if (lights > all_lights) throw nk::ParseError("there are only three lights");
      if (ticks == 0 || ticks > max_ticks) throw nk::ParseError("ticks must be 1 to 40");
```

**Run it.** Nothing has changed for a good pattern: `complete after 11 bytes, 5 steps`. The bad ones come in step 7.

**Why** is the count checked *before* the question whether everything is here? If it says 200, the frame is refused already, and there is no reason to collect 400 bytes first. That is the order from lesson 9. In SNP the length has 32 bits, and the same line is worth much more.

## Step 5: Play it on the breadboard

**Goal.** Light. Put two functions above `main`:

```cpp
void play(const Pattern& pattern, nk::Bench& bench) {
  for (const Step& step : pattern) {
    bench.red->set((step.lights & 0b001) != 0);
    bench.yellow->set((step.lights & 0b010) != 0);
    bench.green->set((step.lights & 0b100) != 0);
    std::this_thread::sleep_for(step.ticks * 50ms);
  }
  bench.red->set(false);
  bench.yellow->set(false);
  bench.green->set(false);
}

void play_example(nk::Bench& bench) {
  PatternDecoder decoder;
  int fed = 0;
  for (const std::uint8_t byte : encode_pattern(chase)) {
    decoder.feed(nk::ByteView(&byte, 1));
    ++fed;
    while (const auto pattern = decoder.next()) {
      std::cout << "complete after " << fed << " bytes" << std::endl;
      play(*pattern, bench);
    }
  }
}
```

And this is the new `main`. The first argument says what to do:

```cpp
int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "example";
  if (mode != "example" && mode != "play" && mode != "serve") {
    std::cerr << "usage: blink_node example | play | serve [ADDRESS]\n";
    return 2;
  }
  if (mode == "example") {
    std::cout << nk::hexdump(encode_pattern(chase));
    return 0;
  }
  try {
    nk::Bench bench = nk::open_bench();
    if (mode == "play") play_example(bench);
  } catch (const std::exception& problem) {
    std::cerr << "blink_node: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it.** Expected on the Pi: with `./blink_node play`, red, yellow and green light up one after the other, then all three together for half a second, and then it is dark. Without the board:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./blink_node play
complete after 11 bytes
[red] ON
[red] off
[yellow] ON
[yellow] off
[green] ON
[red] ON
[yellow] ON
[red] off
[yellow] off
[green] off
```

**Why** switch everything off at the end? A pattern may end with a light on. Your device shouldn't depend on the sender being tidy.

> **Pi 4B limit:** All three LEDs together draw about 12 mA (module 03), far less than the 50 mA for all pins. That is why `0b111` is a legal value. With twenty LEDs on the pins, the *protocol* would have to forbid "all on".

## Step 6: Put it on the network

**Goal.** Take patterns from any program that can open a TCP connection. The server goes above `main`. It serves one client after the other, as in module 08:

```cpp
void serve_client(int client, nk::Bench& bench) {
  nk::set_io_timeout(client, 30s);   // a silent client may not stay
  PatternDecoder decoder;
  std::array<std::uint8_t, 256> chunk{};
  while (const std::size_t count = nk::recv_some(client, chunk)) {
    std::cout << "  " << count << " bytes arrived" << std::endl;
    decoder.feed(nk::ByteView(chunk).first(count));
    while (const auto pattern = decoder.next()) {
      std::cout << "  playing " << pattern->size() << " steps" << std::endl;
      play(*pattern, bench);
    }
  }
}

void serve(const std::string& address, nk::Bench& bench) {
  const nk::UniqueFd listener = nk::tcp_listen(7010, address);
  std::cout << "waiting on " << address << " port 7010" << std::endl;
  while (true) {
    const nk::Accepted client = nk::tcp_accept(listener.get());
    std::cout << "client connected" << std::endl;
    try {
      serve_client(client.fd.get(), bench);
      std::cout << "client finished" << std::endl;
    } catch (const std::exception& problem) {
      std::cout << "client dropped: " << problem.what() << std::endl;
    }
  }
}
```

In `main` one line is missing, below the one with `play_example`:

```cpp
    if (mode == "serve") serve(argc > 2 ? argv[2] : "127.0.0.1", bench);
```

**Run it.** Start `./blink_node serve` in window A. In B, send the five bytes from step 1. `printf` makes the byte 0x02 of `\x02`, and `nc -N` hangs up after sending. Then send the same frame once more, but cut in the middle of the first step, between its lights and its ticks, with two seconds in between:

```text
pi@sentinel:~/bench $ printf '\x02\x01\x0a\x04\x0a' | nc -N 127.0.0.1 7010
pi@sentinel:~/bench $ (printf '\x02\x01'; sleep 2; printf '\x0a\x04\x0a') | nc -N 127.0.0.1 7010
```

Window A, without the board:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./blink_node serve
waiting on 127.0.0.1 port 7010
client connected
  5 bytes arrived
  playing 2 steps
[red] ON
[red] off
[green] ON
[green] off
client finished
client connected
  2 bytes arrived
  3 bytes arrived
  playing 2 steps
[red] ON
[red] off
[green] ON
[green] off
client finished
```

**Why.** The second client delivered 2 bytes, and then 3. A server without a table would have taken the 2 bytes for a message. Yours waited, and played one pattern.

`serve_client` has the two loops from lesson 2. The outer one receives, and the inner one empties the decoder. The `try` in `serve` surrounds one visit, so a mistake costs one visit (module 08, lesson 7).

## Step 7: Be a bad guest

**Goal.** See the limits at work, and see what they miss. Send a word, and then three bytes that begin with a line feed:

```text
pi@sentinel:~/bench $ printf 'hello' | nc -N 127.0.0.1 7010
pi@sentinel:~/bench $ printf '\n\x01\x02' | nc -N 127.0.0.1 7010
```

Window A:

```text
pi@sentinel:~/bench $ NK_SIM=1 ./blink_node serve
waiting on 127.0.0.1 port 7010
client connected
  5 bytes arrived
client dropped: count must be 1 to 16
client connected
  3 bytes arrived
client finished
```

**The first guest is refused.** The `h` is 0x68, that is 104, and 104 steps are too many.

**The second one isn't,** and that is worth a thought. A line feed is 0x0a, so ten steps are announced. That is allowed. Ten steps are 20 bytes, two of them are here, and the decoder waits for 18 more. It says "not yet", and it is right by its rules. Only because `nc -N` hung up did the wait come to an end. Leave out `-N`, and this guest occupies your device for 30 seconds.

This decoder can't see that a stranger is calling. **That** is what magic is for, and why SNP spends two bytes on it.

To play patterns from your laptop, build a tunnel as in module 08, lesson 6. This needs Linux or macOS on the laptop, because PowerShell has no `printf`. On the laptop, in two windows:

```text
laptop $ ssh -N -L 7010:127.0.0.1:7010 pi@sentinel.local
```

```text
laptop $ printf '\x02\x01\x0a\x04\x0a' | nc 127.0.0.1 7010
```

When the pattern has been played, end both with Ctrl-C.

When you have finished, stop in this order: send nothing more, wait until window A says `client finished` and all LEDs are dark, and only then press Ctrl-C. Ctrl-C ends the program at once. In the middle of a pattern, the lines that switch the LEDs off wouldn't run, and an LED may stay on. If that has happened, let `./blink_node play` run to its end: it leaves all three dark.

## What you built

A protocol that fits on a card, with limits that come from the device. An encoder, a decoder that doesn't care how the bytes arrive, and a server that survives cut, glued and wrong input. It has one weakness, and you know its name.

In the lab you build the same parts for SNP. Its header is longer, its length can lie by gigabytes, and its conversation has rules. It starts in the course folder:

```sh
cd ~/course/code
```
