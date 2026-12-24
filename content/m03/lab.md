# Lab: nk/gpio.hpp, the board behind two interfaces

## Goal

Write the header that connects every later program of the course to your breadboard: an LED class and a button class for real pins, and a fake of each for tests. The server in module 08 and the device in module 22 will switch their lights through this file.

## What you already have

- From lesson 3: the line request, `mask` and `bits`, and one owner for each descriptor.
- From lesson 4: the five flags of the button, the debounce attribute, `poll`, and reading an event.
- From lesson 5: the interfaces, the promises of a good fake, and a pipe as a pretend button.
- From module 02: `nk::UniqueFd` and `nk::throw_errno`.
- The starter, in `m03-gpio/lab/starter`:

| File | What to do |
|---|---|
| `include/nk/gpio.hpp` | TODO 1 to 8 |
| `bench_check.cpp` | nothing; a program that tries your header on the board |

The interfaces, the class outlines, `detail::has_input` and the constructor of `FakeInput` are done. `detail` is a namespace for helpers that users of the header should leave alone.

Please leave `netkit/include/nk/gpio.hpp` closed until you are finished. It is the solution.

## Requirements

**`FakeOutput`**

1. A new one is off. `get()` returns the value of the last `set()`.
2. `history()` holds the value of *every* `set()` call in order, also of calls that change nothing.
3. With `verbose`, a call that *changes* the state prints one line to `std::cerr`: `[green] ON` or `[green] off`, with the LED's name in the brackets. Without `verbose`, nothing is printed.

**`FakeInput`**

4. A new one is not pressed. `press()` and `release()` change what `pressed()` returns.
5. Each *change* writes one `EdgeEvent` into the pipe, so that `poll` on `fd()` reports `POLLIN`. Pressing a button that is down, or releasing one that is up, makes no event.
6. `read_event()` returns the events once each, oldest first, and `std::nullopt` when none waits.
7. When the pipe is full, `write` fails with `EAGAIN`. The event is then dropped silently, and `pressed()` still tells the truth. Any other error of `write` becomes an exception.

**The helpers in `detail`**

8. `request_line(chip, line, config)` opens the chip, requests exactly one line with the given config and the consumer name `netkit`, and returns the line's descriptor. The chip's descriptor is closed when the function ends, on every way out.
9. If opening or requesting fails, it throws a `std::system_error` through `throw_errno`. The text contains the chip's path, and for a failed request the line number too.
10. `read_line(fd)` returns true if the first line of the request is active. A failed `ioctl` becomes an exception.

**`GpioOutput` and `GpioInput`**

11. `GpioOutput` requests its line with `GPIO_V2_LINE_FLAG_OUTPUT` and no other flag. `set()` makes one `ioctl` with `mask` 1. A failed `ioctl` becomes an exception.
12. `GpioInput` requests its line with input, pull-up, active-low, and both edges. It has one attribute: the debounce time in microseconds, for line 0 of the request.
13. `GpioInput::read_event()` never waits. It returns `std::nullopt` when nothing is there. Otherwise it returns the oldest event, where a rising edge means `pressed`, with the kernel's time stamp unchanged.
14. If `read` fails with `EINTR`, try again. Any other error becomes an exception. (The tests can't produce an `EINTR`, so check this one by reading your code.)

> **Common mistake:** In TODO 4, storing the result of `open` in an `int`. All goes well until the request fails and throws. Then nobody closes the chip. Each number the kernel gives you goes into a `UniqueFd` at once.

## Suggested path

Start with the fakes. They need no hardware knowledge, and they show you what the real classes must promise.

| Step | Function | Tests afterwards |
|---|---|---|
| TODO 1 | `FakeOutput::set` | 2/11 |
| TODO 2 | `FakeInput::change` (parts a and b) | 4/11 |
| TODO 3 | `FakeInput::read_event` | 5/11 |
| TODO 4 | `detail::request_line` | 7/11 |
| TODO 5 | `detail::read_line` | 8/11 |
| TODO 6 | `GpioOutput` (constructor and `set`) | 9/11 |
| TODO 7 | `GpioInput` constructor | 10/11 |
| TODO 8 | `GpioInput::read_event` | 11/11 |

If `check.sh` ends with `BUILD FAILED`, no test has run yet. Read the first error it prints: it names a file and a line, and that is nearly always the function you changed last.

The starter throws in every unfinished function, so the tests tell you which TODO they are waiting for. Delete the `throw` and the `(void)` lines when you fill in a function. A `(void)name;` only stops the compiler from complaining about an unused name.

One thing in the code may look new. The member `line_` starts as an empty `UniqueFd`, and the constructor's body assigns the real one. That is the move assignment you wrote in module 02.

## Hints

<details><summary>TODO 1: in which order?</summary>
Compare the new value with <code>on_</code> <em>before</em> you overwrite <code>on_</code>. Printing depends on the comparison; storing does not.
</details>

<details><summary>TODO 2: what do I pass to write?</summary>
The address and the size of the struct, as in <code>demos/pipe_events.cpp</code>. The writing end is <code>write_end_.get()</code>.
</details>

<details><summary>TODO 2: how do I ignore only EAGAIN?</summary>
Two conditions joined with <code>&amp;&amp;</code>: the result is below 0, and <code>errno</code> is something else than <code>EAGAIN</code>. Then throw.
</details>

<details><summary>TODO 3 and 8: how do I know whether something waits?</summary>
<code>detail::has_input(fd)</code> is there for you. It is a <code>poll</code> with a timeout of 0.
</details>

<details><summary>TODO 4: where do I start?</summary>
With parts 1 to 3 of <code>demos/blink.cpp</code>. Replace the fixed numbers and names by the parameters. <code>std::to_string(line)</code> turns the line number into text for the message.
</details>

<details><summary>TODO 4: the test says that the chip is still open</summary>
Which object owns the number that <code>open</code> gave you? If the answer is "none", that is the leak.
</details>

<details><summary>TODO 5: how do I look at the lowest bit?</summary>
<code>values.bits &amp; 1</code> keeps only the first switch of the row. The result is 1 or 0; compare it with 0. The <code>&amp;</code> between two numbers keeps the switches that are on in both.
</details>

<details><summary>TODO 7: which fields?</summary>
<code>request_button</code> in <code>demos/button_events.cpp</code> sets the same ones, but on <code>request.config</code>. Here you fill a <code>gpio_v2_line_config</code> of your own and pass it to <code>request_line</code>. <code>debounce.count()</code> is the number of microseconds; <code>static_cast&lt;std::uint32_t&gt;(...)</code> makes it fit the field.
</details>

<details><summary>TODO 8: how do I repeat after EINTR?</summary>
Put <code>read</code> into the condition of a <code>while</code>: as long as the result is below 0, look at <code>errno</code>. If it is not <code>EINTR</code>, throw. If it is, the loop tries again.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 03
pi@sentinel:~/course/code $ SAN=1 ./check.sh 03
```

The tests need no hardware. The test program brings its own `ioctl` and plays the kernel, so it can look at your request and tell you what is wrong with it:

```text
  FAIL  TODO 7: GpioInput asks for pull-up, active-low, both edges and debounce
        ACTIVE_LOW is missing: pressed and released would be swapped
```

## On the bench

Now the real kernel and the real circuit, with *your* header:

```text
pi@sentinel:~/course/code $ cmake -S m03-gpio -B build/m03
pi@sentinel:~/course/code $ cmake --build build/m03 -j2
pi@sentinel:~/course/code $ ./build/m03/lab_bench_check
```

Expected on the Pi: red, yellow and green light up in turn. Then each press lights one LED for as long as you hold the button, and the next press takes the next LED. When you let go, the program prints how long you held it, such as `held for 214 ms`. After five quiet seconds it ends with `all off`.

If the tests pass and the board stays dark, go to the table "Nothing lights up" in lesson 2 and begin with `gpioset`.

> **Pi 4B limit:** `bench_check` never has more than one LED on, so one pin gives 4 mA and the others nothing. Even with all three on, your 330 Ω resistors keep each pin below 8 mA and the whole board near 12 mA of the allowed 50.

## Stretch goals

- Compile your `crossing.cpp` from the tutorial with `-I m03-gpio/lab/starter/include` *before* `-Inetkit/include`. It then runs on your own header.
- Write a program that tells a short press from a long one (over 800 ms), using `timestamp_ns`. Test the decision with invented events before you try it with your finger.
- Run `lab_bench_check` while `gpiomon` from lesson 4 is watching GPIO23 in a second terminal. Predict the message first.
