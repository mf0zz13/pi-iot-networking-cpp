# Lab: `nk/i2c.hpp` and `nk/sensor.hpp`

## Goal

Write the two headers behind `bench.temperature->read()`: a bus that reads and writes registers, and three sensors that look the same from outside. At the end, `open_bench()` brings your whole breadboard to life with your own code. The tests need no hardware. The last part of the lab does.

## What you already have

- From lesson 5: a chip as a `std::map`, and `find`. From lesson 6: `i2c_msg`, `I2C_RDWR`, and one transaction for two messages.
- From lesson 7: the three steps from two bytes to degrees, and the sign. From lesson 8: `Reading`, `Sensor`, and the wave.
- From module 04: `ByteReader`, `ByteWriter`, `sign_extend` and `ParseError`. From module 02: `throw_errno`, and the habit of making its text *before* the call.
- The starter, in `m05-i2c-sensor/lab/starter`:

| File | What to do |
|---|---|
| `include/nk/sensor.hpp` | TODO 1, 3, 4 and 5 |
| `include/nk/i2c.hpp` | TODO 2, 6, 7 and 8 |
| `include/nk/bench.hpp`, `thermo.cpp` | nothing; `open_bench()`, and a program that uses your headers |

These parts are done:

| Given | What it does |
|---|---|
| `I2cBus`, `Sensor`, `Reading`, `unix_ms_now()` | the panels and types from lesson 8 |
| `detail::device_name(addr)` | the text for errors, such as `I2C device 0x48` |
| `LinuxI2cBus`, constructor | opens `/dev/i2c-1`, and keeps it in `fd_` |
| `LinuxI2cBus::longest_message` | 8192. The kernel takes no more bytes in one message |
| `LinuxI2cBus::check_length(length, longest)` | throws a `std::invalid_argument` if `length` is above `longest` |
| `LinuxI2cBus::message(addr, flags, buffer, length)` | fills in one `i2c_msg` |
| `FakeI2cBus::set_register`, `write_register` | put bytes into the pretend chip |
| `FakeI2cBus::device(addr)` | gives you the chip's `std::map` from register numbers to `Bytes`. If there is no such chip, it throws with the code `ENXIO` |
| `CpuTempSensor::read`, first half | opens the file, and reads it into `text`. `size` is the number of characters |

All commands start in `~/course/code`:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ nano m05-i2c-sensor/lab/starter/include/nk/sensor.hpp
```

Please leave `netkit/include/nk/i2c.hpp` and `sensor.hpp` closed until you are finished. They are the solution.

## Requirements

1. **`decode_tmp102(two_bytes)`** returns degrees Celsius, exact and signed, as in lesson 7. If there are not exactly two bytes, it throws a `ParseError`. You choose the text.
2. **`FakeI2cBus::read_register(addr, reg, n)`** always returns exactly `n` bytes. If the register holds more, return the first `n`. If it holds fewer, fill up at the end with `0xFF`. A register that was never set gives `n` times `0xFF`. This is our own rule for the pretend chip (lesson 5). A chip that doesn't exist throws a `std::system_error` with the code `ENXIO`, and asking never creates one.
3. **`Tmp102::read()`** asks the chip at `addr_` for the two bytes of register `0x00`, once per call, and writes nothing to the chip. The reading has the metric `temperature`, the unit `C`, and the time `unix_ms_now()`. Exceptions from the bus are not caught.
4. **`CpuTempSensor::read()`** turns thousandths of a degree into degrees, without losing the fraction: `48312` is 48.312, and negative numbers work too. Only the `size` characters that were read count. All of them together must be one whole number, with or without one newline at the end, as for `cputemp` in module 01. Anything else throws a `ParseError`: `48.212`, `hot`, or an empty file. The metric is `cpu_temperature`, the unit `C`, and the time `unix_ms_now()`.
5. **`SimulatedSensor::read()`** returns `base + swing × sin(2π × step / 60)`, with the metric `temperature`, the unit `C`, and the time `unix_ms_now()`. The first reading is step 0, so it is exactly `base`. The wave goes up first. Step 60 is step 0 again. Each sensor counts its own steps.
6. **`LinuxI2cBus::transfer(messages, count, addr)`** gives all messages to the kernel in **one** `ioctl` with `I2C_RDWR`. Only the result `count` is a success: all messages were carried out (lesson 6). Everything else throws a `std::system_error` through `throw_errno`, with the text from `device_name(addr)`. If the result is negative, the code is the one in `errno`: `EREMOTEIO` becomes `ENXIO`, and every other code, such as `ETIMEDOUT`, stays as it is. If the result is 0 or more, but not `count`, the code is `EIO`.
7. **`LinuxI2cBus::read_register(addr, reg, n)`** sends one transaction with exactly two messages: a write (flags `0`) of the single byte `reg`, and then a read (flags `I2C_M_RD`) of `n` bytes. It returns the `n` bytes. Up to 8192 bytes are allowed. A larger `n` throws a `std::invalid_argument`, before you make a buffer and before the bus is used.
8. **`LinuxI2cBus::write_register(addr, reg, data)`** sends one transaction with exactly one message (flags `0`): `reg`, followed by all bytes of `data`. The register number takes one of the 8192 places, so `data` may have up to 8191 bytes. More throw a `std::invalid_argument`, before you copy them and before the bus is used.

## Suggested path

Follow the numbers. The first five need no bus, and after the third you have a whole sensor that works without hardware.

| After | Function | Tests passed |
|---|---|---|
| the start | – | 0/22 |
| TODO 1 | `decode_tmp102` | 3/22 |
| TODO 2 | `FakeI2cBus::read_register` | 6/22 |
| TODO 3 | `Tmp102::read` | 8/22 |
| TODO 4 | `CpuTempSensor::read` | 11/22 |
| TODO 5 | `SimulatedSensor::read` | 15/22 |
| TODO 6 | `LinuxI2cBus::transfer` | 15/22, because nothing calls it yet |
| TODO 7 | `LinuxI2cBus::read_register` | 20/22 |
| TODO 8 | `LinuxI2cBus::write_register` | 22/22 |

Run `./check.sh 05` after each one. When you fill in a function, delete its `throw`, and the `(void)` line if there is one. A `(void)name;` only stops the compiler from complaining about an unused name.

If `check.sh` ends with `BUILD FAILED`, no test has run yet. Read the first error: it names a file and a line, and that is nearly always the function you changed last.

## Hints

<details><summary>TODO 1: which tools from module 04 fit?</summary>
A <code>ByteReader</code> reads both bytes with <code>u16()</code>. Shift the result right by 4. <code>sign_extend(…, 12)</code> finds the sign.
</details>

<details><summary>TODO 1: the compiler complains about a conversion</summary>
<code>u16() &gt;&gt; 4</code> is an <code>int</code> (module 04, lesson 4), and <code>sign_extend</code> wants a <code>std::uint32_t</code>. Turn the <code>u16()</code> into a <code>std::uint32_t</code> first, and shift that.
</details>

<details><summary>TODO 1: all numbers come out without a fraction</summary>
<code>sign_extend</code> returns a whole number, and a whole number divided by 16 is a whole number. Multiply by 0.0625, or divide by 16.0.
</details>

<details><summary>TODO 2: "exactly n bytes, the rest ff"?</summary>
Begin with the worst case: <code>Bytes result(n, 0xFF)</code> is a vector of <code>n</code> bytes that are all <code>ff</code>. Then copy the real bytes over it, as many as there are, but never more than <code>n</code>.
</details>

<details><summary>TODO 2: a strong hint</summary>
Take <code>device(addr)</code> by reference. Use <code>find(reg)</code>, and not <code>[reg]</code>. If something was found, <code>found-&gt;second</code> holds the bytes. A loop copies them: as long as <code>i</code> is below <code>n</code> <em>and</em> below <code>found-&gt;second.size()</code>.
</details>

<details><summary>TODO 3: how do I fill in a Reading?</summary>
In the order of its fields, in braces: <code>return {"temperature", …, "C", unix_ms_now()};</code>. <code>FixedSensor</code> in <code>demos/any_sensor.cpp</code> does the same.
</details>

<details><summary>TODO 4: reading a number out of characters</summary>
<code>std::from_chars</code> needs the beginning and the end. The end is <code>text + size</code>, because what lies behind it was never read. Its result has two fields: <code>ec</code> is <code>std::errc{}</code> if there was a number, and <code>ptr</code> is the place where it stopped. You need both, as in step 3 of the tutorial in module 01.
</details>

<details><summary>TODO 5: the wave is wrong from the first value</summary>
Work out the angle from <code>step_</code> <em>before</em> you move <code>step_</code> on. To get from 59 back to 0, use the remainder: <code>(step_ + 1) % 60</code>.
</details>

<details><summary>TODO 6: what exactly do I give to ioctl?</summary>
Lesson 6 shows it: an <code>i2c_rdwr_ioctl_data</code> with the array and the count, and then its address. Keep the result in a variable, because you ask two questions about it: is it negative, and is it <code>count</code>?
</details>

<details><summary>TODO 6: how do I change the code of the error?</summary>
The failed <code>ioctl</code> has set <code>errno</code>, and <code>throw_errno</code> will look at it. So change <code>errno</code> between the two: after the <code>ioctl</code>, before <code>throw_errno</code>. After a broken-off transaction nobody has set it, and you set it to <code>EIO</code> yourself.
</details>

<details><summary>TODO 7 and 8: where does the length check go?</summary>
To the very top. <code>Bytes result(n)</code> asks for the memory at once, and with a wrong <code>n</code> that may be more than the Pi has. Compare the size that you were given, not a sum: <code>longest_message - 1</code> on the other side does the same, and can't overflow.
</details>

<details><summary>TODO 7: the chip's bytes don't arrive</summary>
The kernel writes into your buffer, so it needs its full size before the call: <code>Bytes result(n)</code>. Pass <code>result.data()</code>. And look at the flag of the second message.
</details>

<details><summary>TODO 7: a strong hint</summary>
Make an array: <code>i2c_msg messages[2] = {message(…), message(…)};</code>. The first buffer is <code>&amp;reg</code>, one byte long. Then call <code>transfer(messages, 2, addr)</code>, once.
</details>

<details><summary>TODO 8: one message, but two sources</summary>
The register number and the data have to lie side by side in memory. A <code>ByteWriter</code> puts them there. Keep the finished <code>Bytes</code> in a variable, so that it lives until <code>transfer</code> is back.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 05
pi@sentinel:~/course/code $ SAN=1 ./check.sh 05
```

The test program brings its own `ioctl`. It plays the kernel and a chip at `0x48`, and writes down what you ask for. This is what you see if you read with two separate transactions:

```text
  FAIL  TODO 6+7: a read is one transaction: write the register number, then read
        test_i2c_sensor.cpp:321: number_of_transactions was 2, expected 1
```

The lab is finished when both commands end with `22/22 passed`. If the second one stops before the tests, with a message about Valgrind, module 01, lesson 6, has a table for that.

## On the bench

The program `lab_thermo` is `thermo.cpp`, built with *your* headers. `check.sh` builds in a folder of its own, so bring `build/m05` up to date first. Then ask for the four registers:

```text
pi@sentinel:~/course/code $ cmake --build build/m05 -j2
pi@sentinel:~/course/code $ ./build/m05/lab_thermo regs
```

Expected on the Pi, if the sensor has had its power for a moment, and nobody has written to it:

```text
register 0:  0000  17 50                                             |.P|
register 1:  0000  60 a0                                             |`.|
register 2:  0000  4b 00                                             |K.|
register 3:  0000  50 00                                             |P.|
```

Register 1 says `60 a0`, as we expect in a normal room after power-up (lesson 5): your bus reads registers. The first line depends on your room. Decode it with your pencil. Then look at readings, four per second, while the green LED blinks along:

```text
pi@sentinel:~/course/code $ ./build/m05/lab_thermo 20
```

**Without a TMP102**, `regs` ends like this. Expected on the Pi:

```text
No TMP102 (I2C device 0x48: No such device or address): using the CPU temperature instead
lab_thermo: I2C device 0x48: No such device or address
```

The last line is your own exception, from TODO 6, and so is the reason in the first one. `lab_thermo 20` works, and prints `cpu_temperature`.

**Without a Pi**, use `NK_SIM=1`:

```text
pi@sentinel:~/course/code $ NK_SIM=1 ./build/m05/lab_thermo regs
register 0:  0000  15 00                                             |..|
register 1:  0000  ff ff                                             |..|
register 2:  0000  ff ff                                             |..|
register 3:  0000  ff ff                                             |..|
```

The pretend chip has a temperature of 21 °C, and no other register. The `ff ff` is our rule for that.

> **Pi 4B limit:** `lab_thermo` asks four times per second, because with its settings after power-up the TMP102 measures no faster. Between the questions it sleeps, and the processor stays cool. That matters here more than elsewhere: it sits a hand's width from your thermometer.

## Stretch goals

- Registers 2 and 3 are the alarm limits, with the same layout as the temperature. Decode `4b 00` and `50 00` with your pencil, and look the two values up in the datasheet.
- Write a function `nk::Reading median_of_three(nk::Sensor& sensor)`. It takes three readings and returns the one in the middle. Why is it better than an average if one value is wild? Try it with a `ScriptedSensor` from lesson 10.
- Write a class `FlakySensor` that throws a `std::system_error` on every fifth `read()`. What does your LED thermometer do with it? What *should* a device do?
