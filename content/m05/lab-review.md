# Lab walkthrough: `nk/i2c.hpp` and `nk/sensor.hpp`

Keep your own version open beside this text. If your tests pass and your code looks different, compare the reasons and not the letters. Passing tests are strong evidence and no proof, so check your version against the eight requirements too. The complete solution is in `m05-i2c-sensor/lab/solution/include/nk/`. The failure messages below are real: each wrong version was built and tested on a Pi 4B.

## What was given: the panels

```cpp
struct I2cBus {
  virtual ~I2cBus() = default;
  virtual Bytes read_register(std::uint8_t addr, std::uint8_t reg, std::size_t n) = 0;
  virtual void write_register(std::uint8_t addr, std::uint8_t reg, ByteView data) = 0;
};
```

```cpp
struct Reading {
  std::string metric;     // what was measured, e.g. "temperature"
  double value;
  std::string unit;       // e.g. "C"
  std::int64_t unix_ms;   // when: milliseconds since 1970-01-01 UTC
};

inline std::int64_t unix_ms_now() {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  return std::chrono::duration_cast<std::chrono::milliseconds>(now).count();
}

struct Sensor {
  virtual ~Sensor() = default;
  virtual Reading read() = 0;
};
```

Everything after this keeps these promises, with a chip behind them or without one. One small helper gives all errors the same words:

```cpp
inline std::string device_name(std::uint8_t addr) {
  const char* const digits = "0123456789abcdef";
  return std::string("I2C device 0x") + digits[addr >> 4] + digits[addr & 0xF];
}
```

Two nibbles, two digits, as in your hexdump. The address then stands in the message as it does in the datasheet and in `i2cdetect`.

## TODO 1: two bytes to degrees

```cpp
// The TMP102 sends 12 bits, most significant first, at the top of two bytes:
//   TTTTTTTT TTTT0000     one step is 1/16 degree Celsius; negative values: two's complement
// This only calculates. It does not check that the lowest four bits are 0.
inline double decode_tmp102(ByteView two_bytes) {
  if (two_bytes.size() != 2) throw ParseError("TMP102: expected 2 bytes");
  const std::uint32_t raw = static_cast<std::uint32_t>(ByteReader(two_bytes).u16()) >> 4;
  return sign_extend(raw, 12) * 0.0625;
}
```

The three steps from your sheet. `u16()` joins, `>> 4` drops the empty bits, `sign_extend` finds the minus sign, and the multiplication turns steps into degrees. The result is exact, because 0.0625 is 1/16, and a `double` holds sixteenths without rounding. That is why the tests may compare with `==`.

A `ByteReader` would throw by itself if there were too few bytes. It wouldn't complain about three. The first line covers both.

The function calculates, and no more. It would turn `ff ff` into −0.0625 as well, although no TMP102 answers that (lesson 7). A chip that is missing must be noticed on the bus, and that is your work in TODO 6.

| Wrong version | What the test says |
|---|---|
| no sign: `return raw * 0.0625;` | `nk::decode_tmp102(Bytes{0xFF, 0xF0}) was 255.938, expected -0.0625` |
| `static_cast<std::int16_t>(raw)` after the shift | the same: the sign bit is no longer on top |
| `sign_extend(raw, 12) / 16` | `nk::decode_tmp102(Bytes{0x17, 0x50}) was 23, expected 23.3125` |

The first two pass the test for temperatures above zero. If that were the only one, you would find out in January.

There is a shorter way that is right as well. Cast to `std::int16_t` **before** the shift, while the sign bit is still on top, and divide by 256.0: once by 16 for the four empty bits, and once by 16 for the steps.

## TODO 2: the pretend chip

```cpp
  Bytes read_register(std::uint8_t addr, std::uint8_t reg, std::size_t n) override {
    const std::map<std::uint8_t, Bytes>& registers = device(addr);
    // Our rule for the pretend chip: a byte that it does not have is 0xFF, like a wire that
    // nobody pulls. A real chip may answer something else.
    Bytes result(n, 0xFF);
    const auto found = registers.find(reg);
    if (found != registers.end()) {
      std::copy_n(found->second.begin(), std::min(n, found->second.size()), result.begin());
    }
    return result;
  }
```

`std::copy_n(from, count, to)` copies `count` elements. A loop does the same. The important part is the smaller of the two sizes. More than `n` would run past `result`, and more than `size()` would run past the register. The `0xFF` is our rule, chosen because a wire that nobody pulls reads as 1. Don't take it for the behaviour of a real chip.

Two maps sit inside each other: from the address to the chip, and from the register to the bytes. `device(addr)` was given. It takes the first step, and answers for a missing chip exactly as the real bus does:

```cpp
  void set_register(std::uint8_t addr, std::uint8_t reg, Bytes value) {
    devices_[addr][reg] = std::move(value);
  }
  void write_register(std::uint8_t addr, std::uint8_t reg, ByteView data) override {
    device(addr)[reg] = Bytes(data.begin(), data.end());
  }

  std::map<std::uint8_t, Bytes>& device(std::uint8_t addr) {
    const auto found = devices_.find(addr);
    if (found == devices_.end()) {
      const std::string what = detail::device_name(addr);
      errno = ENXIO;
      throw_errno(what);
    }
    return found->second;
  }

  std::map<std::uint8_t, std::map<std::uint8_t, Bytes>> devices_;   // address → register → value
```

Here the square brackets are wanted, but only in `set_register`: setting the first register is what plugs the chip in.

**A wrong version people write:** `devices_[addr]` in place of `device(addr)` in `read_register`. The question creates a chip that nobody plugged in:

```text
  FAIL  TODO 2: the fake bus reports a missing chip like the real one
        test_i2c_sensor.cpp:161: error_for_missing_chip was no std::system_error, expected ENXIO
```

**Another one:** returning what is stored, without looking at `n`. The test says `hex(bus.read_register(0x48, 0x00, 2)) was 19 80 33, expected 19 80`.

A fake that is kinder than the real thing is dangerous. It hides exactly the faults that you wanted to test.

## TODO 3: the sensor on the bus

```cpp
class Tmp102 : public Sensor {
 public:
  // Only refers to the bus: several chips can share it. The bus must live longer than this.
  explicit Tmp102(I2cBus& bus, std::uint8_t addr = 0x48) : bus_(bus), addr_(addr) {}

  Reading read() override {
    constexpr std::uint8_t temperature_register = 0x00;
    const Bytes raw = bus_.read_register(addr_, temperature_register, 2);
    return {"temperature", decode_tmp102(raw), "C", unix_ms_now()};
  }

 private:
  I2cBus& bus_;
  std::uint8_t addr_;
};
```

Three lines, and none of them knows whether the bus is real. The constant gives the bare `0x00` a name.

**A wrong version people write:** `0x48` in the call, although the constructor was given an address. With one sensor on the desk you never notice. The test plugs in a chip at another address: `Tmp102(bus, 0x4b) asked another chip: use addr_`.

**Another one:** a `try` around the call that returns 0 degrees. Then `open_bench()` could never find out that the chip is missing, and your log would show a frost. The test says `error_for_missing_sensor was no std::system_error, expected ENXIO`.

## TODO 4: the processor's temperature

```cpp
  Reading read() override {
    // Open it again for each reading: the kernel produces the text when the file is read.
    const std::string what = "CPU temperature in " + path_;   // before the calls: it may change errno
    const UniqueFd fd(::open(path_.c_str(), O_RDONLY | O_CLOEXEC));
    if (!fd) throw_errno(what);
    char text[32];
    ssize_t size = ::read(fd.get(), text, sizeof text);
    while (size < 0 && errno == EINTR) size = ::read(fd.get(), text, sizeof text);
    if (size < 0) throw_errno(what);
    const char* end = text + size;
    if (size > 0 && end[-1] == '\n') --end;   // the kernel ends its text with a newline
    int millidegrees = 0;
    const auto result = std::from_chars(text, end, millidegrees);
    if (result.ec != std::errc{} || result.ptr != end) {   // without `ptr`, "48.212" counts as 48
      throw ParseError(path_ + ": not a whole number");
    }
    return {"cpu_temperature", millidegrees / 1000.0, "C", unix_ms_now()};
  }
```

Your part begins at `end`. The newline comes off first. Then there are two questions, the same as for `cputemp` in module 01: was there a number (`ec`), and did it go up to the end (`ptr`)? If `size` is 0, the range is empty, and `ec` says "no number".

`text + size` is the end of what was *read*. Behind it lie characters that nobody has set.

**A wrong version people write:** `from_chars(text, text + 32, …)`, up to "the end of the buffer". With a newline at the end of the text it works by luck. The test leaves the newline out, and fills the rest of the buffer with sevens: `the text '21500' gave a ParseError, expected 21.5. Where does your number end?`

| Wrong version | What the test says |
|---|---|
| `millidegrees / 1000` | `r.value was 48, expected 48.312`, and the compiler warns too |
| `ptr` ignored | `expected cpu_reading("48.212\n") to throw nk::ParseError` |
| `ec` and `ptr` ignored | `expected cpu_reading("hot\n") to throw nk::ParseError` |

Without the look at `ptr`, `48.212` counts as a clean 48, and the sensor reports 0.048 °C. Without both, the text `hot` leaves `millidegrees` at 0, and the processor is at freezing point.

## TODO 5: a wave that you can predict

```cpp
  Reading read() override {
    const double angle = 2.0 * std::numbers::pi * step_ / 60.0;
    step_ = (step_ + 1) % 60;
    return {"temperature", base_ + swing_ * std::sin(angle), "C", unix_ms_now()};
  }
```

The angle comes from the old `step_`. Only then does `step_` move on. With the two lines exchanged, the first reading is already step 1: `r.value was 20.5226, expected 20`.

The tests ask for more than the top and the bottom. At step 5 the angle is 30 degrees, and its sine is one half. A zigzag line or a staircase could pass at the quarters of the round, and would fail there.

`% 60` keeps `step_` between 0 and 59. Without it the counter grows for as long as the program runs, and after some years an `int` overflows. Get used to asking that question. A device isn't restarted every evening.

**A wrong version people write:** 360 in place of 2π. `std::sin` takes the number for radians, and the wave jumps about: `step 5 was 15.0598, expected 22.5 (base 20, swing 5)`.

## TODO 6: one call to the kernel

```cpp
  void transfer(i2c_msg* messages, unsigned count, std::uint8_t addr) {
    const std::string what = detail::device_name(addr);   // before the call, as above
    i2c_rdwr_ioctl_data request{messages, count};
    const int done = ::ioctl(fd_.get(), I2C_RDWR, &request);   // how many messages were carried out
    if (done == static_cast<int>(count)) return;
    if (done >= 0) {
      errno = EIO;   // only a part of them. The kernel gives no reason, so we choose one
    } else if (errno == EREMOTEIO) {
      // "Nobody acknowledged the address" is EREMOTEIO on the Pi and ENXIO on many other
      // machines. Always report ENXIO, so callers have only one case to handle.
      errno = ENXIO;
    }
    throw_errno(what);
  }
```

`I2C_RDWR` returns the **number of messages** that were carried out. So there are three cases, and not two:

| Result | Meaning | What we do |
|---|---|---|
| `count` | all of them | return |
| negative | an error, with a reason in `errno` | translate `EREMOTEIO`, and throw |
| 0 or more, but not `count` | the transaction broke off | choose `EIO`, "the bus is in trouble", and throw |

The third case is easy to forget, because no good day shows it to you. In `read_register`, a result of 1 means that the chip got the register number and that nobody has filled your buffer. It still holds the zeros it was made with, and they decode to 0 °C. The test program plays that case.

If you wrote `== 0` for a success, the tests say `I2C device 0x48: Success`. An error with the text "Success" always means: the call was fine, and the question about it was wrong.

`what` is made first. Making a text can change `errno`, and afterwards the reason would be lost (module 02). As above, says the comment. It means the constructor, which was given and does the same:

```cpp
  explicit LinuxI2cBus(const std::string& path = "/dev/i2c-1") {
    const std::string what = "open " + path;   // before the call: making a text may change errno
    fd_.reset(::open(path.c_str(), O_RDWR | O_CLOEXEC));
    if (!fd_) throw_errno(what);
  }
```

| Wrong version | What the test says |
|---|---|
| `>= 0` counts as a success | `error_for_half_a_transaction was no std::system_error, expected EIO` |
| no translation | `error_for_missing_chip was EREMOTEIO, expected ENXIO` |
| every error becomes `ENXIO` | `error_for_stuck_wire was ENXIO, expected ETIMEDOUT` |

The last one throws information away. `ENXIO` means "nobody is there". `ETIMEDOUT` and `EIO` mean "the bus is in trouble". Whoever stands before the breadboard needs to know which.

## TODO 7: read a register

```cpp
  Bytes read_register(std::uint8_t addr, std::uint8_t reg, std::size_t n) override {
    check_length(n, longest_message);
    Bytes result(n);
    // Two messages: "I want register `reg`", then "now send me n bytes". They must travel as
    // ONE transaction, or another program could talk to the chip in between and
    // select a different register.
    i2c_msg messages[2] = {message(addr, 0, &reg, 1), message(addr, I2C_M_RD, result.data(), n)};
    transfer(messages, 2, addr);
    return result;
  }
```

The check comes first, because `Bytes result(n)` asks for the memory at once. If the check came only in `message`, a wrong `n` would do its damage before that. The test asks for the largest number that a `std::size_t` can hold: `a read of 18446744073709551615 bytes gave 'cannot create std::vector larger than max_size()', expected std::invalid_argument`.

Then `Bytes result(n)` makes the room. The kernel gets a bare pointer and a length, and never asks how large the vector is. `&reg` points to the function's own copy of the parameter, and that lives until the function returns.

**A wrong version people write:** two calls of `transfer`, one for each message.

```text
  FAIL  TODO 6+7: a read is one transaction: write the register number, then read
        test_i2c_sensor.cpp:321: number_of_transactions was 2, expected 1
```

This one is mean, because it *works* on your bench. It fails on the day when a second program asks the same chip at the same moment (lesson 6). The test can't wait for that day, so it counts transactions.

**Another one:** the flag `I2C_M_RD` is missing. Then nothing is read. The Pi *sends* your empty buffer to the chip: `hex(bus.read_register(0x48, 0x00, 2)) was 00 00, expected a0 a1`. `00 00` would decode to a clean 0 °C.

The limit, the check and the helper `message` were given:

```cpp
  static constexpr std::size_t longest_message = 8192;   // the kernel takes no more

  // Ask this before you make a buffer: a wrong length may be larger than the memory.
  static void check_length(std::size_t length, std::size_t longest) {
    if (length > longest) throw std::invalid_argument("I2C message too long");
  }

  static i2c_msg message(std::uint8_t addr, unsigned flags, std::uint8_t* buffer, std::size_t length) {
    check_length(length, longest_message);   // the 16-bit field below would cut a big number
    i2c_msg m{};
    m.addr = addr;
    m.flags = static_cast<std::uint16_t>(flags);
    m.len = static_cast<std::uint16_t>(length);
    m.buf = buffer;
    return m;
  }
```

`len` has 16 bits. A length of 70,000 would arrive as 4464, and the caller would believe that all 70,000 bytes are real. The length comes from somebody's program and not from outside, so it is a `std::invalid_argument` and no `ParseError`.

## TODO 8: write a register

```cpp
  void write_register(std::uint8_t addr, std::uint8_t reg, ByteView data) override {
    check_length(data.size(), longest_message - 1);        // one byte is for the register number
    Bytes out = ByteWriter().u8(reg).bytes(data).take();   // register number first, then the data
    i2c_msg only = message(addr, 0, out.data(), out.size());
    transfer(&only, 1, addr);
  }
```

The chip takes the first byte after its address as the number of the register, and all others as data. So everything has to be in one message. The register number takes one place, and 8191 are left for the data. We compare `data.size()` with `longest_message - 1` and don't calculate `data.size() + 1`: a sum of sizes can overflow, and a difference of two constants can't. `out` has a name, because it must live until `transfer` is back.

**A wrong version people write:** two messages, because `read_register` has two. The test says `number_of_messages was 2, expected 1`. The second message begins with a new start, and after a start the chip expects a register number. It would take the first data byte for one.

## Where these headers go next

`nk/bench.hpp` was given. Read it with new eyes, this part above all:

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

Each line rests on a decision of yours. The constructor throws if I2C is switched off. The first `read()` throws if nobody answers. Both are a `std::system_error`, so one `catch` is enough, and the text of the exception says which it was.

| Module | Uses it for |
|---|---|
| 07 | a client that sends your first reading to a laptop |
| 09 | the same reading as a message of the course's own protocol |
| 12 | a thread of its own for the sensor, which sleeps in `ioctl` while others work |
| 20 | readings with their time, kept safe while the network is away |
| 22 | the finished device: `open_bench()` is one of its first lines |

If a later program behaves strangely, `lab_thermo regs` tells you within a second whether the bus still answers.

Part 1 ends here. You have a Pi that senses, decides and shows. Nobody outside the room knows about it yet. Module 06 asks what lies between your Pi and the rest of the world.
