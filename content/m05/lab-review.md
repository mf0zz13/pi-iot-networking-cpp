# Lab walkthrough: `nk/i2c.hpp` and `nk/sensor.hpp`

Your version may look different and still be right. The tests decide that. This walkthrough follows the numbers of the TODOs. For each one you get the code, the reason, and a wrong version that people really write. The failure messages come from compiling and testing those wrong versions.

The complete headers are in `m05-i2c-sensor/lab/solution/include/nk/`.

## TODO 1: read a register

```cpp
  Bytes read_register(std::uint8_t addr, std::uint8_t reg, std::size_t n) override {
    Bytes result(n);
    // Two messages: "I want register `reg`", then "now send me n bytes". They must travel as
    // ONE transaction, or another program could talk to the chip in between and
    // select a different register.
    i2c_msg messages[2] = {message(addr, 0, &reg, 1), message(addr, I2C_M_RD, result.data(), n)};
    transfer(messages, 2, addr);
    return result;
  }
```

`Bytes result(n)` makes room first. The kernel gets a bare pointer and a length, and writes there without asking how large the vector is. `&reg` points to the function's own copy of the parameter, which lives until the function returns. That is long enough.

**A wrong version people write:** two calls.

```cpp
transfer(&messages[0], 1, addr);
transfer(&messages[1], 1, addr);
```

```text
  FAIL  TODO 1+3: a read is one transaction: write the register number, then read
        test_i2c.cpp:96: number_of_transactions was 2, expected 1
```

This one is mean, because it *works* on your bench. It fails on the day when a second program uses the same chip at the same moment, and then you get the content of another register, with no error. The test can't wait for that day, so it counts transactions.

**Another one:** the flag is missing on the second message. Then the Pi sends your empty buffer to the chip and doesn't read anything:

```text
        test_i2c.cpp:88: hex(bus.read_register(0x48, 0x00, 2)) was 00 00, expected a0 a1
```

`00 00` would decode to a clean 0 °C. Worse, you meant to ask, and on the wire you gave an order: whatever lies in your buffer goes to the chip.

## TODO 2: write a register

```cpp
  void write_register(std::uint8_t addr, std::uint8_t reg, ByteView data) override {
    Bytes out = ByteWriter().u8(reg).bytes(data).take();   // register number first, then the data
    i2c_msg only = message(addr, 0, out.data(), out.size());
    transfer(&only, 1, addr);
  }
```

The chip takes the first byte after its address as the register number, and everything after that as data. So all of it must be in one message. Your `ByteWriter` from module 04 lines up the bytes, and `take()` hands them over. `out` has a name because it must outlive the call.

**A wrong version:** two messages, one with the number and one with the data. It looks like `read_register`, so it is tempting.

```text
        test_i2c.cpp:111: number_of_messages was 2, expected 1
```

The second message begins with a new start, and after a start the chip expects a register number again. It would take the first data byte for one.

## TODO 3: one call to the kernel

```cpp
  void transfer(i2c_msg* messages, unsigned count, std::uint8_t addr) {
    i2c_rdwr_ioctl_data request{messages, count};
    if (::ioctl(fd_.get(), I2C_RDWR, &request) >= 0) return;
    // "Nobody acknowledged the address" is EREMOTEIO on the Pi and ENXIO on many other
    // machines. Always report ENXIO, so callers have only one case to handle.
    if (errno == EREMOTEIO) errno = ENXIO;
    throw_errno("I2C device " + std::to_string(addr));
  }
```

A successful `I2C_RDWR` returns the number of messages, so the test is `>= 0` and not `== 0`.

There is a detail in the last line. `std::to_string` and the `+` run *before* `throw_errno` reads `errno`. Module 02 warned that library calls may overwrite it. These two only build a short text in memory. They don't touch `errno` unless the memory runs out, and in that case you get a different exception anyway. If you prefer to be strict, save `errno` first and put it back.

**Wrong version 1:** no translation. On the Pi, callers would then see `EREMOTEIO`:

```text
        test_i2c.cpp:119: error_of([&] { bus.read_register(0x10, 0x00, 1); }) was EREMOTEIO, expected ENXIO
```

**Wrong version 2:** every error becomes `ENXIO`.

```text
        test_i2c.cpp:126: error_of([&] { bus.read_register(0x48, 0x00, 2); }) was ENXIO, expected ETIMEDOUT
```

`ETIMEDOUT` tells you that a wire is stuck, and `ENXIO` that nobody is there. Those are different repairs, so don't throw the difference away.

## The given helper: `message`

```cpp
  static i2c_msg message(std::uint8_t addr, unsigned flags, std::uint8_t* buffer, std::size_t length) {
    // The kernel's limit. Without the check, the 16-bit length field would cut a big number.
    if (length > 8192) throw std::invalid_argument("I2C message too long");
    i2c_msg m{};
    m.addr = addr;
    m.flags = static_cast<std::uint16_t>(flags);
    m.len = static_cast<std::uint16_t>(length);
    m.buf = buffer;
    return m;
  }
```

`len` has 16 bits. A length of 70,000 would arrive as 4464, and the caller would believe that all 70,000 bytes are real. The check stands in one place, like the bounds check in your `ByteReader`.

## TODO 4: the pretend chip

```cpp
  Bytes read_register(std::uint8_t addr, std::uint8_t reg, std::size_t n) override {
    const std::map<std::uint8_t, Bytes>& registers = device(addr);
    // Pull-up resistors hold an I2C wire at 1 when nobody drives it, so bytes that the chip
    // does not send arrive as 0xFF.
    Bytes result(n, 0xFF);
    const auto found = registers.find(reg);
    if (found != registers.end()) {
      std::copy_n(found->second.begin(), std::min(n, found->second.size()), result.begin());
    }
    return result;
  }
```

`std::copy_n(from, count, to)` copies `count` elements. A loop does the same. The important part is the smaller of the two sizes: more than `n` would run past `result`, and more than `size()` would run past the register.

The two maps sit inside each other: address to chip, and register to bytes. `device(addr)` does the first step and throws `ENXIO` for a missing chip, exactly as the real bus does. So code that handles a missing sensor can be tested without pulling out a wire.

**Wrong version 1:** return what is stored.

```text
        test_i2c.cpp:140: hex(bus.read_register(0x48, 0x00, 2)) was 19 80 33, expected 19 80
```

**Wrong version 2:** use `devices_[addr]` in place of `device(addr)`. The square brackets create a chip that nobody plugged in:

```text
        test_i2c.cpp:155: error_of([&] { bus.read_register(0x49, 0x00, 2); }) was no std::system_error, expected ENXIO
```

A fake that is friendlier than the real thing is dangerous. It hides exactly the errors that you wanted to test.

## TODO 5: two bytes to degrees

```cpp
inline double decode_tmp102(ByteView two_bytes) {
  if (two_bytes.size() != 2) throw ParseError("TMP102: expected 2 bytes");
  const std::uint32_t raw = static_cast<std::uint32_t>(ByteReader(two_bytes).u16()) >> 4;
  return sign_extend(raw, 12) * 0.0625;
}
```

These are the three steps from your paper. `u16()` joins, `>> 4` drops the empty bits, `sign_extend(raw, 12)` finds the minus sign, and the multiplication turns steps into degrees. The result is exact, because 0.0625 is 1/16, and a `double` stores sixteenths without rounding. That is why the tests may compare with `==`.

A `ByteReader` would throw on too few bytes by itself. It would not complain about three. The size check covers both.

**Wrong version 1:** no sign extension. All the warm tests pass.

```text
        test_sensor.cpp:20: nk::decode_tmp102(Bytes{0xFF, 0xF0}) was 255.938, expected -0.0625
```

**Wrong version 2:** `sign_extend(raw, 12) / 16`. Both sides are whole numbers, so the fraction is lost before the result becomes a `double`:

```text
        test_sensor.cpp:12: nk::decode_tmp102(Bytes{0x17, 0x50}) was 23, expected 23.3125
```

## TODO 6: the sensor on the bus

```cpp
  Reading read() override {
    constexpr std::uint8_t temperature_register = 0x00;
    const Bytes raw = bus_.read_register(addr_, temperature_register, 2);
    return {"temperature", decode_tmp102(raw), "C", unix_ms_now()};
  }
```

Three lines, and none of them knows whether the bus is real. The named constant says what the `0x00` means. The braces fill the `Reading` in the order of its fields.

Nothing is caught here. If the chip is gone, the `system_error` travels up to somebody who can decide. `open_bench()` is such a place: it catches exactly this exception and switches to the processor's temperature. Had `read()` returned 0 on failure, that switch could never happen, and your log would show a frost.

**A wrong version:** `0x48` written into the call, although the constructor takes an address.

```text
        test_sensor.cpp:49: nk::Tmp102(bus, 0x49).read().value was 25, expected 30
```

## TODO 7: the processor's temperature

```cpp
    int millidegrees = 0;
    if (std::from_chars(text, text + size, millidegrees).ec != std::errc{}) {
      throw ParseError(path_ + " does not contain a number");
    }
    return {"cpu_temperature", millidegrees / 1000.0, "C", unix_ms_now()};
```

`text + size` is the end of what was *read*. Behind it lie 20-odd bytes that nobody has set. `from_chars` stops at the newline by itself. If `size` is 0, the range is empty, and that counts as "no number".

**A wrong version:** divide by `1000`. It gives 48 and not 48.312, the same trap as in TODO 5:

```text
        test_sensor.cpp:72: r.value was 48, expected 48.312
```

**Another one:** ignore `ec`. The text `hot` leaves `millidegrees` at 0, and the sensor reports 0 °C. The test says `expected cpu_reading("hot\n") to throw nk::ParseError`.

## TODO 8: a wave you can predict

```cpp
  Reading read() override {
    const double angle = 2.0 * std::numbers::pi * step_ / 60.0;
    step_ = (step_ + 1) % 60;
    return {"temperature", base_ + swing_ * std::sin(angle), "C", unix_ms_now()};
  }
```

The angle is computed from the old `step_`. Only then does `step_` move on. With the two lines swapped, the first reading is already step 1:

```text
        test_sensor.cpp:87: r.value was 20.5226, expected 20
```

`% 60` keeps `step_` between 0 and 59. Without it the counter would grow for as long as the program runs, and after years of readings an `int` overflows. Get used to asking that question. A device is not restarted every evening.

## The bench on top

Now read `nk/bench.hpp` with new eyes. This is the heart of it:

```cpp
  try {
    bench.bus = std::make_unique<LinuxI2cBus>();
    bench.temperature = std::make_unique<Tmp102>(*bench.bus);
    bench.temperature->read();           // does it answer?
  } catch (const std::system_error& problem) {
    std::cerr << "No TMP102 (" << problem.what() << "): using the CPU temperature instead\n";
    if (!bench.bus) bench.bus = std::make_unique<FakeI2cBus>();   // a bus without any device
    bench.temperature = std::make_unique<CpuTempSensor>();
  }
```

Every line depends on a decision you made. The `LinuxI2cBus` constructor throws if I2C is switched off. The first `read()` throws if nobody answers. Both are `std::system_error`, so one `catch` is enough. If there is no bus at all, a `FakeI2cBus` without chips takes its place. It says `ENXIO` to everybody, so `bench.bus` is never null and nobody has to test for that.

## What you have, and where it goes

| Module | Uses it for |
|---|---|
| 07 | a client program that sends your first `Reading` to a laptop |
| 09 | the same reading as a message of the course's own protocol |
| 12 | a thread of its own for the sensor, which sleeps in `ioctl` while others work |
| 20 | readings with their time, kept safe while the network is away |
| 22 | the finished device: `open_bench()` is one of its first lines |

`open_bench()` is the ground that everything from here on stands on. If a later program behaves strangely, `lab_thermo` tells you within seconds whether the breadboard is all right.

Part 1 ends here. You have a Pi that senses, decides and shows. Nobody outside the room knows about it yet. Module 06 asks what lies between your Pi and the rest of the world.
