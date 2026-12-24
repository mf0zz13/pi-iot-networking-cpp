# Tutorial: blink_node, light patterns over the network

We design a tiny protocol together and build the device that speaks it. You send a light pattern as a few bytes, and the three LEDs play it. The protocol is not SNP. It is smaller, so that you can practise everything the lab needs (encode, decode in pieces, refuse nonsense) on something you can finish in one sitting.

You need the breadboard from module 03, two SSH sessions to the Pi and about 40 minutes. The finished program is `m09-framing/tutorial/blink_node.cpp`. Type your own version:

```text
pi@sentinel:~ $ mkdir -p ~/bench && cd ~/bench
pi@sentinel:~/bench $ nano blink_node.cpp
```

Your user needs access to the GPIO pins. On Raspberry Pi OS the user `pi` has it already, through the group `gpio`. No `sudo` anywhere in this tutorial.

**Without the breadboard:** put `NK_SIM=1` in front of the command, as in `NK_SIM=1 ./blink_node play`. The LEDs then become lines of text.

## Step 1: Design it on paper

**Goal:** a format, before any code.

A pattern is a list of steps. One step says which lights are on, and for how long. With three LEDs, the lights fit into three bits, as in module 04. The time can be a small number of ticks of 50 ms.

```text
 frame:  | count | step 1        | step 2        | ...
         |  u8   | lights | ticks| lights | ticks|
 lights: bit 0 = red, bit 1 = yellow, bit 2 = green
```

The first byte is a length prefix. It counts steps and not bytes, so `count * 2` bytes follow it. Write down one example by hand: red for 0.5 s, then green for 0.5 s.

**What you should have:** `02 01 0a 04 0a`. Two steps; red (1) for ten ticks; green (4) for ten ticks.

**Why no magic and no version?** To keep the exercise small. You will see in step 7 what we lose.

## Step 2: Encode

**Goal:** turn a pattern into bytes and look at them.

Start the file with the includes, the format and the encoder:

```cpp
#include <array>
#include <chrono>
#include <cstdint>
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

// ---- step 1: the format ------------------------------------------------------------

constexpr std::size_t max_steps = 16;
constexpr std::uint8_t max_ticks = 40;   // 40 * 50 ms = 2 seconds
constexpr std::uint8_t all_lights = 0b111;

struct Step {
  std::uint8_t lights;
  std::uint8_t ticks;
};
using Pattern = std::vector<Step>;

const Pattern chase{{0b001, 4}, {0b010, 4}, {0b100, 4}, {0b111, 10}, {0b000, 2}};

// ---- step 2: encode ----------------------------------------------------------------

nk::Bytes encode_pattern(const Pattern& pattern) {
  // A wrong pattern here is our own bug, not bad input from outside.
  if (pattern.empty() || pattern.size() > max_steps) throw std::length_error("1 to 16 steps");
  nk::ByteWriter writer;
  writer.u8(static_cast<std::uint8_t>(pattern.size()));
  for (const Step& step : pattern) writer.u8(step.lights).u8(step.ticks);
  return writer.take();
}
```

Add a first `main` below it. We will replace it twice:

```cpp
int main() {
  std::cout << nk::hexdump(encode_pattern(chase));
}
```

Build and run it:

```text
pi@sentinel:~/bench $ g++ -std=c++20 -Wall -Wextra -Wpedantic -I ~/course/code/netkit/include blink_node.cpp -o blink_node
pi@sentinel:~/bench $ ./blink_node
0000  05 01 04 02 04 04 04 07  0a 00 02                 |...........|
```

**What you should see:** a count of 5, then five pairs. Check two of them against `chase`.

**Why throw `std::length_error`?** A pattern with 17 steps in our own program is our own bug. It should be loud, and it should not look like bad input from a stranger, which is `ParseError`.

## Step 3: Decode, in pieces of any size

**Goal:** a decoder that gives a pattern back, even if the bytes come one at a time.

Put this between `encode_pattern` and `main`:

```cpp
class PatternDecoder {
 public:
  void feed(nk::ByteView data) { buffer_.insert(buffer_.end(), data.begin(), data.end()); }

  std::optional<Pattern> next() {
    if (buffer_.empty()) return std::nullopt;   // not even the count is here
    nk::ByteReader reader(buffer_);
    const std::size_t count = reader.u8();
    if (reader.remaining() < count * 2) return std::nullopt;   // steps still on their way

    Pattern pattern;
    for (std::size_t i = 0; i < count; ++i) {
      const std::uint8_t lights = reader.u8();
      const std::uint8_t ticks = reader.u8();
      pattern.push_back({lights, ticks});
    }
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(reader.position()));
    return pattern;
  }

 private:
  nk::Bytes buffer_;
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
    if (const auto pattern = decoder.next()) {
      std::cout << "complete after " << fed << " bytes, " << pattern->size() << " steps\n";
    }
  }
}
```

**What you should see:**

```text
complete after 11 bytes, 5 steps
```

**Why it works.** `ByteReader` reads from the buffer but removes nothing. As long as something is missing, we return `nullopt` and the buffer stays as it was. The next call starts again at the count. Only when the whole frame has been read does `erase` take it off the table. `reader.position()` is the number of bytes we have used. The `static_cast` is there because moving an iterator takes a signed number.

`nk::ByteView(&byte, 1)` is a view of exactly one byte. Feeding single bytes is the hardest test for a decoder, and it costs one loop.

## Step 4: Refuse nonsense

**Goal:** limits.

Which limits does a protocol need whose length is a single byte? Memory is safe already: 255 steps are 510 bytes at most. The danger here is **time**. A legal frame with 255 steps of 255 ticks keeps the LEDs, and the whole program, busy for 54 minutes. That frame has 511 bytes, and anybody can send it.

So the format gets limits: 1 to 16 steps, 1 to 40 ticks. The longest pattern then takes 16 × 2 s = 32 seconds. Add the first check directly after reading `count`:

```cpp
    if (count == 0 || count > max_steps) throw nk::ParseError("count must be 1 to 16");
```

And two more in the loop, before `push_back`:

```cpp
      if (lights > all_lights) throw nk::ParseError("there are only three lights");
      if (ticks == 0 || ticks > max_ticks) throw nk::ParseError("ticks must be 1 to 40");
```

**What you should see:** build and run again. Nothing has changed for a good pattern.

**Why check `count` before waiting?** If the count is 200, the frame is already refused, and there is no reason to collect 400 more bytes first. The same thought is worth much more in SNP, where the length has 32 bits.

## Step 5: Play it on the breadboard

**Goal:** light.

Above `main`, add:

```cpp
void play(const Pattern& pattern, nk::Bench& bench) {
  for (const Step& step : pattern) {
    bench.red->set((step.lights & 0b001) != 0);
    bench.yellow->set((step.lights & 0b010) != 0);
    bench.green->set((step.lights & 0b100) != 0);
    std::this_thread::sleep_for(step.ticks * std::chrono::milliseconds(50));
  }
  bench.red->set(false);
  bench.yellow->set(false);
  bench.green->set(false);
}
```

Replace `main` with the start of the final version. It chooses by the first argument:

```cpp
int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "example";
  if (mode == "example") {
    std::cout << nk::hexdump(encode_pattern(chase));
    return 0;
  }
  nk::Bench bench = nk::open_bench();
  if (mode == "play") {
    PatternDecoder decoder;
    int fed = 0;
    for (const std::uint8_t byte : encode_pattern(chase)) {
      decoder.feed(nk::ByteView(&byte, 1));
      ++fed;
      if (const auto pattern = decoder.next()) {
        std::cout << "complete after " << fed << " bytes" << std::endl;
        play(*pattern, bench);
      }
    }
  }
}
```

Run `./blink_node play`.

**What you should see.** Expected on the Pi: red, yellow, green one after the other, then all three together for half a second, then dark. With `NK_SIM=1`:

```text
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

**Why switch everything off at the end?** A pattern may end with a light on. The device should not depend on the sender being tidy.

> **Pi 4B limit:** All three LEDs together draw about 12 mA, as calculated in module 03, far below the 50 mA that all pins may supply together. That is why `0b111` is a legal value. With twenty LEDs on the pins, the protocol would have to forbid "all on".

## Step 6: Put it on the network

**Goal:** receive patterns from any program that can open a TCP connection.

Add the server above `main`. It is an iterative server, as in module 08:

```cpp
void serve_client(int client, nk::Bench& bench) {
  nk::set_io_timeout(client, std::chrono::seconds(30));   // a silent client may not stay
  PatternDecoder decoder;
  std::array<std::uint8_t, 256> chunk{};
  while (true) {
    const std::size_t n = nk::recv_some(client, chunk);
    if (n == 0) return;
    std::cout << "  " << n << " bytes arrived" << std::endl;
    decoder.feed(nk::ByteView(chunk).first(n));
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

`main` gets two more branches, `serve` and an answer to a wrong word. This is the complete and final `main`; replace the old one with it:

```cpp
int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "example";
  if (mode == "example") {
    std::cout << nk::hexdump(encode_pattern(chase));
    return 0;
  }
  nk::Bench bench = nk::open_bench();
  if (mode == "play") {
    PatternDecoder decoder;
    int fed = 0;
    for (const std::uint8_t byte : encode_pattern(chase)) {
      decoder.feed(nk::ByteView(&byte, 1));
      ++fed;
      if (const auto pattern = decoder.next()) {
        std::cout << "complete after " << fed << " bytes" << std::endl;
        play(*pattern, bench);
      }
    }
  } else if (mode == "serve") {
    serve(argc > 2 ? argv[2] : "127.0.0.1", bench);
  } else {
    std::cerr << "usage: blink_node example | play | serve [address]\n";
    return 2;
  }
}
```

Build it with the same command as in step 2. Start `./blink_node serve` in the first session. In the second session, send the five bytes from step 1. `printf` turns `\x02` into the byte 0x02. `nc -N` closes the connection after sending:

```text
pi@sentinel:~ $ printf '\x02\x01\x0a\x04\x0a' | nc -N 127.0.0.1 7010
```

Then the same frame, cut in the middle of a step, with two seconds between the halves:

```text
pi@sentinel:~ $ (printf '\x02\x01\x0a'; sleep 2; printf '\x04\x0a') | nc -N 127.0.0.1 7010
```

**What you should see** in the first session (simulated here; with the breadboard you see light instead of the `[red]` lines):

```text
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
  3 bytes arrived
  2 bytes arrived
  playing 2 steps
[red] ON
[red] off
[green] ON
[green] off
client finished
```

**Why this is the moment of truth.** The second client delivered 3 bytes and then 2. A server without a decoder would have taken the 3 bytes for a message. Yours waited, and played one pattern.

`serve_client` has the two loops from lesson 2: the outer one receives, the inner one empties the decoder. An exception ends this client only, because the `try` is inside the accept loop.

## Step 7: Be a bad guest

**Goal:** see the limits work, and see what they miss.

```text
pi@sentinel:~ $ printf 'hello' | nc -N 127.0.0.1 7010
```

**What you should see** in the first session:

```text
client connected
  5 bytes arrived
client dropped: count must be 1 to 16
```

The `h` is 0x68 = 104, and 104 steps are too many. Good. Now a different stranger, whose three bytes begin with a line break:

```text
pi@sentinel:~ $ printf '\n\x01\x02' | nc -N 127.0.0.1 7010
```

```text
client connected
  3 bytes arrived
client finished
```

No complaint. A newline is 0x0a, so for the decoder this is the start of a good frame with 10 steps. Ten steps are 20 bytes, 2 are here, and it waits for 18 more. Only the hang-up of `nc` ended the wait. Leave out `-N`, and the client occupies the server for 30 seconds. **That** is what a magic number is for, and why SNP spends two bytes on it.

To play patterns from your laptop, start `./blink_node serve 0.0.0.0` and send to `sentinel.local` instead of `127.0.0.1`. Do this in your home network only, and stop the server with Ctrl-C afterwards: anybody who can reach the port can use it. (On macOS, leave out `-N`. On Windows, use a second SSH session.)

## What you have now

- A protocol that fits on a card, with limits that come from the device.
- An encoder, a streaming decoder, and a server that survives cut, glued and wrong input.
- One weakness you know by name.

In the lab you build the same three parts for SNP. It has a longer header, a length that can lie by gigabytes, and a conversation with rules.
