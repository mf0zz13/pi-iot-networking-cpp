# Lab: `nk/i2c.hpp` and `nk/sensor.hpp`

## Goal

Write the two headers behind `bench.temperature->read()`: a bus that carries registers, and three sensors that all look the same from outside. When you are done, `open_bench()`, which is given to you, brings your whole breadboard to life with your own code. The tests need no hardware. The last part of the lab does.

## What you already have

Your files are in `m05-i2c-sensor/lab/starter/include/nk/`. The finished `i2c.hpp` and `sensor.hpp` that the tutorial used are in `netkit/include/nk/`. The lab's programs and tests look in your folder first, so your version is the one that counts here.

From module 04 you need `Bytes` (a vector that owns its bytes), `ByteView` (a read-only look at somebody else's bytes; a `Bytes` converts to it by itself) and `ParseError` (the exception for damaged data).

| Given | What it does |
|---|---|
| `I2cBus`, `Sensor`, `Reading`, `unix_ms_now()` | the interfaces and types from lesson 5 |
| `LinuxI2cBus` constructor | opens `/dev/i2c-1` and keeps it in `fd_` |
| `LinuxI2cBus::message(addr, flags, buffer, length)` | fills in one `i2c_msg`; throws `std::invalid_argument` if it is longer than the kernel allows (8192 bytes) |
| `FakeI2cBus::set_register`, `write_register` | put bytes into the pretend chip |
| `FakeI2cBus::device(addr)` | returns the chip's `std::map` from register number to `Bytes`; throws `ENXIO` if there is no chip |
| `CpuTempSensor::read`, first half | reads the file into `text`. The code `EINTR` means that the kernel broke off the call before it delivered anything, so it tries again |
| `nk/bench.hpp`, `lab/starter/thermo.cpp` | complete |

In each TODO, delete the `throw` line and the `(void)…` line.

## Requirements

1. **`LinuxI2cBus::read_register(addr, reg, n)`** sends one transaction with exactly two messages: a write (flags `0`) of the single byte `reg`, then a read (flags `I2C_M_RD`) of `n` bytes. It returns the `n` bytes.
2. **`LinuxI2cBus::write_register(addr, reg, data)`** sends one transaction with exactly one message (flags `0`): `reg`, followed by all bytes of `data`.
3. Both build their messages with `message()`, so a length above the limit throws `std::invalid_argument` before the bus is used.
4. **`LinuxI2cBus::transfer(messages, count, addr)`** passes everything to the kernel in one `ioctl` with `I2C_RDWR`. If that fails, it throws `std::system_error` through `throw_errno`. The code `EREMOTEIO` becomes `ENXIO`. Every other code, such as `ETIMEDOUT`, stays as it is.
5. **`FakeI2cBus::read_register(addr, reg, n)`** always returns exactly `n` bytes. If the register holds more, return the first `n`. If it holds fewer, fill up at the end with `0xFF`. A register that was never set gives `n` times `0xFF`. A chip that doesn't exist throws `std::system_error` with `ENXIO`, and reading never creates one.
6. **`decode_tmp102(two_bytes)`** returns degrees Celsius as in lesson 4, exact and signed. If there are not exactly two bytes, it throws `ParseError`. The text is up to you.
7. **`Tmp102::read()`** reads two bytes from register `0x00` of the chip at `addr_`, on every call. The reading has the metric `temperature`, the unit `C` and the time `unix_ms_now()`. Exceptions from the bus are not caught.
8. **`CpuTempSensor::read()`** turns thousandths of a degree into degrees without losing the fraction: `48312` is 48.312, and negative numbers work too. Text that doesn't start with a number, or an empty file, throws `ParseError`. The metric is `cpu_temperature`, the unit `C`.
9. **`SimulatedSensor::read()`** returns `base + swing × sin(2π × step / 60)`, with metric `temperature` and unit `C`. The first reading is step 0, so it is exactly `base`. The wave goes up first, reaches the top at step 15 and the bottom at step 45. Step 60 is step 0 again.

## Suggested path

Run `./check.sh 05` after each step. While tests fail, each of the three test programs prints its own count. In this order you should see:

| After TODO | `test_bench` | `test_i2c` | `test_sensor` |
|---|---|---|---|
| 5 | 0/2 | 0/9 | 3/9 |
| 4 | 0/2 | 3/9 | 3/9 |
| 6 | 1/2 | 3/9 | 5/9 |
| 3 | 1/2 | 3/9 | 5/9 |
| 1 | 1/2 | 6/9 | 5/9 |
| 2 | 1/2 | 9/9 | 5/9 |
| 7 | 1/2 | 9/9 | 7/9 |
| 8 | 2/2 | 9/9 | 9/9 |

TODO 3 changes no count by itself. Only 1 and 2 call it. A program with all its tests green shows `Passed` in the list and no count until the whole lab is done.

1. **TODO 5**, `decode_tmp102`. It depends on nothing else, and you did it on paper.
2. **TODO 4**, the fake bus.
3. **TODO 6**, `Tmp102::read`. It needs both, and now a whole sensor works without hardware.
4. **TODO 3**, then **1** and **2**, the real bus. The tests for 1 and 2 need 3.
5. **TODO 7** and **8**, the two other sensors.

## Hints

<details><summary>TODO 5: which tools from module 04 fit?</summary>
A <code>ByteReader</code> reads both bytes with <code>u16()</code>. Shift the result right by 4. Then <code>sign_extend(…, 12)</code> does the rest. Lesson 4 has the last step.
</details>

<details><summary>TODO 5: my shifted value won't go into sign_extend without a warning</summary>
<code>u16() &gt;&gt; 4</code> is an <code>int</code>, because small types are promoted. Turn the <code>u16()</code> into a <code>std::uint32_t</code> first and shift afterwards, or store the result in a <code>const std::uint32_t</code> with a cast.
</details>

<details><summary>TODO 4: how do I get "exactly n bytes, the rest ff"?</summary>
Start from the result you want in the worst case: <code>Bytes result(n, 0xFF)</code> is a vector of n bytes that are all <code>ff</code>. Then copy as many real bytes over it as there are, but never more than n.
</details>

<details><summary>TODO 4: a strong hint</summary>
Take <code>device(addr)</code> by reference. Use <code>find(reg)</code>, not <code>[reg]</code>. If something was found, <code>found-&gt;second</code> holds the bytes. Copy the smaller of <code>n</code> and <code>found-&gt;second.size()</code> of them, with a loop.
</details>

<details><summary>TODO 1: the chip's bytes don't arrive</summary>
The kernel writes into your buffer, so the buffer needs its full size before the call: <code>Bytes result(n)</code>. Pass <code>result.data()</code>. Also check the flag of the second message.
</details>

<details><summary>TODO 1: a strong hint</summary>
Make an array, <code>i2c_msg messages[2] = {message(…), message(…)};</code>. The first buffer is <code>&amp;reg</code>, one byte long. Then call <code>transfer(messages, 2, addr)</code> once.
</details>

<details><summary>TODO 2: one message, but two sources</summary>
The register number and the data must lie next to each other in memory. A <code>ByteWriter</code> puts them there. Keep the finished <code>Bytes</code> in a variable, so that it lives until <code>transfer</code> returns.
</details>

<details><summary>TODO 3: what exactly do I pass to ioctl?</summary>
Lesson 3 shows it: an <code>i2c_rdwr_ioctl_data</code> with the array and the count, and then its address. Change <code>errno</code> before you call <code>throw_errno</code>, because that function reads it.
</details>

<details><summary>TODO 7: reading a number out of characters</summary>
<code>std::from_chars</code> from module 01 needs the start and the end of the text. The end is <code>text + size</code>, not <code>text + 32</code>. Its result has a field <code>ec</code>, and <code>std::errc{}</code> means that all went well.
</details>

<details><summary>TODO 8: the wave is wrong from the first value</summary>
Compute the angle from <code>step_</code> before you move <code>step_</code> on. To get back to 0 after 59, use the remainder: <code>(step_ + 1) % 60</code>.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 05
pi@sentinel:~/course/code $ SAN=1 ./check.sh 05
```

You are done when both end with these three lines:

```text
2/2 passed
9/9 passed
9/9 passed
```

The tests replace the C library's `ioctl` with their own, which plays a chip at `0x48` and writes down your messages. This is what you see if you read with two separate transactions:

```text
  FAIL  TODO 1+3: a read is one transaction: write the register number, then read
        test_i2c.cpp:96: number_of_transactions was 2, expected 1
```

## On the bench

The program `lab_thermo` runs on *your* headers. Build it with the module's other programs, then ask the four registers, without `sudo`:

```text
pi@sentinel:~/course/code $ cmake -S m05-i2c-sensor -B build/m05
pi@sentinel:~/course/code $ cmake --build build/m05 -j2
pi@sentinel:~/course/code $ ./build/m05/lab_thermo regs
```

Expected on the Pi (the first line depends on your room):

```text
register 0:  0000  17 50                                             |.P|
register 1:  0000  60 a0                                             |`.|
register 2:  0000  4b 00                                             |K.|
register 3:  0000  50 00                                             |P.|
```

If register 1 says `60 a0`, your bus works. Then look at readings, four per second, with the green LED blinking along:

```text
pi@sentinel:~/course/code $ ./build/m05/lab_thermo 20
```

**Without a TMP102**, `regs` ends with `error: I2C device 72: No such device or address`. That is your own exception, from TODO 3. Plain `./build/m05/lab_thermo 20` prints `cpu_temperature` and works.

**Without a Pi**, `NK_SIM=1 ./build/m05/lab_thermo regs` shows `15 00` in register 0, and `ff ff` in the others, which the pretend chip doesn't have.

## Stretch goals

1. Registers 2 and 3 are the alarm limits. They have the same layout as the temperature. Decode them with your pencil. After power-up, the lower one is 75 °C and the upper one 80 °C.
2. Write a `Reading median_of_three(nk::Sensor&)` that takes three readings and returns the one in the middle. Try it on a `ScriptedSensor` with one wild value.
3. Write a class `FlakySensor` that throws a `std::system_error` on every fifth `read()`. What does your LED thermometer do with it? What *should* a device do?
