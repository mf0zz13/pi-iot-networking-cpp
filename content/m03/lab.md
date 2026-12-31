# Lab: nk/gpio.hpp, the board behind two interfaces

## Goal

Write the header that connects every later program of the course to your breadboard: an LED class and a button class for real pins, and a fake of each for tests. The server in module 08 and the device in module 22 will switch their lights through this file.

## What you already have

- From lesson 4: the line request, `mask` and `bits`, and one owner for each descriptor.
- From lessons 5 to 7: the five flags of the button, `poll`, reading an event, and the debounce attribute.
- From lessons 8 and 9: the interfaces, the promises of a good fake, and a pipe as a pretend button.
- From module 02: `nk::UniqueFd` and `nk::throw_errno`.
- The starter, in `m03-gpio/lab/starter`:

| File | What to do |
|---|---|
| `include/nk/gpio.hpp` | TODO 1 to 8 |
| `bench_check.cpp` | nothing; a program that tries your header on the board |

The interfaces, the class outlines, `detail::has_input`, the constructor of `FakeInput` and the check of the debounce time in `GpioInput` are done. `detail` is a namespace for helpers that users of the header should leave alone. All commands start in `~/course/code`:

```text
pi@sentinel:~ $ cd ~/course/code
pi@sentinel:~/course/code $ nano m03-gpio/lab/starter/include/nk/gpio.hpp
```

Please leave `netkit/include/nk/gpio.hpp` closed until you are finished. It is the solution.

## Requirements

**`FakeOutput`**

1. A new one is off. `get()` returns the value of the last `set()`.
2. `history()` holds the value of *every* `set()` call in order, also of calls that change nothing.
3. With `verbose`, a call that *changes* the state prints one line to `std::cerr`: `[green] ON` or `[green] off`, with the LED's name in the brackets. Without `verbose`, nothing is printed.

**`FakeInput`**

4. A new one is not pressed. `press()` and `release()` change what `pressed()` returns.
5. Each *change* writes one `EdgeEvent` into the pipe, so that `poll` on `fd()` reports `POLLIN`. Pressing a button that is down, or releasing one that is up, makes no event.
6. `read_event()` returns the events once each, oldest first, and `std::nullopt` when none waits. If its `read` fails with `EINTR`, try again. Any other error becomes an exception, and so does a `read` that brings less than a whole event.
7. When the pipe is full, `write` fails with `EAGAIN`. The event is then dropped silently and not tried again, and `pressed()` still tells the truth, right after a dropped press as well as after a dropped release. Any other error of `write` becomes an exception.

**The helpers in `detail`**

8. `request_line(chip, line, config)` opens the chip, requests exactly one line with the given config and the consumer name `netkit`, and returns the line's descriptor. The chip's descriptor is closed when the function ends, on every way out.
9. If opening or requesting fails, it throws a `std::system_error` through `throw_errno`. The text contains the chip's path, and for a failed request the line number too.
10. `read_line(fd)` returns true if the first line of the request is active. A failed `ioctl` becomes an exception.

**`GpioOutput` and `GpioInput`**

11. `GpioOutput` requests its line with `GPIO_V2_LINE_FLAG_OUTPUT` and no other flag. `set()` makes one `ioctl` with `mask` 1. A failed `ioctl` becomes an exception.
12. `GpioInput` requests its line with input, pull-up, active-low and both edges, and no other flag. It has one attribute: the debounce time in microseconds, for the first line of the request. A time below 0 or above 4,294,967,295 µs doesn't fit into the kernel's field. The given check refuses it with a `std::invalid_argument`, so leave it at the top.
13. `GpioInput::read_event()` never waits. It returns `std::nullopt` when nothing is there. Otherwise it returns the oldest event, where a rising edge means `pressed`, with the kernel's time stamp unchanged.
14. For its `read`, requirement 6 holds as well: `EINTR` is repeated, and any other error, or less than a whole event, is an exception.

> **Common mistake:** In TODO 4, storing the result of `open` in an `int`. All goes well until the request fails and throws. Then nobody closes the chip. Each number the kernel gives you goes into a `UniqueFd` at once.

## Suggested path

Start with the fakes. They need no hardware knowledge, and they show you what the real classes must promise.

| After | Function | Tests passed |
|---|---|---|
| the start | – | 0/16 |
| TODO 1 | `FakeOutput::set` | 2/16 |
| TODO 2 | `FakeInput::change` (parts a and b) | 5/16 |
| TODO 3 | `FakeInput::read_event` | 7/16 |
| TODO 4 | `detail::request_line` | 9/16 |
| TODO 5 | `detail::read_line` | 10/16 |
| TODO 6 | `GpioOutput` (parts a and b) | 12/16 |
| TODO 7 | `GpioInput` constructor | 13/16 |
| TODO 8 | `GpioInput::read_event` | 16/16 |

Run `./check.sh 03` after each one. The starter throws in every unfinished function, so the tests tell you which TODO they are waiting for. When you fill in a function, delete its `throw`, and the `(void)` lines that say so. A `(void)name;` only stops the compiler from complaining about an unused name.

If `check.sh` ends with `BUILD FAILED`, no test has run yet. Read the first error it prints: it names a file and a line, and that is nearly always the function you changed last.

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

<details><summary>TODO 3 and 8: how do I repeat after EINTR?</summary>
Keep the result of <code>read</code> in a variable of type <code>ssize_t</code>. <em>While</em> it is below 0 and <code>errno</code> is <code>EINTR</code>, call <code>read</code> again. After the loop there are two questions left: is it still below 0? And is it <code>sizeof event</code>?
</details>

<details><summary>TODO 4: where do I start?</summary>
With parts 1 to 3 of <code>demos/blink.cpp</code>. Replace the fixed numbers and names by the parameters. <code>chip.c_str()</code> gives <code>open</code> the path, and <code>std::to_string(line)</code> turns the line number into text for the message.
</details>

<details><summary>TODO 4: a note says that the request is refused</summary>
The note above the failure names the reason: <code>num_lines</code>, or rubbish in the spare fields. The table in lesson 4 lists every field that you have to fill in.
</details>

<details><summary>TODO 4: the test says that the chip is still open</summary>
Which object owns the number that <code>open</code> gave you? If the answer is "none", that is the leak.
</details>

<details><summary>TODO 5: how do I look at the first switch?</summary>
<code>values.bits &amp; 1</code> keeps only the first switch of the row. The result is 1 or 0; compare it with 0. The <code>&amp;</code> between two numbers keeps the switches that are on in both.
</details>

<details><summary>TODO 7: which fields?</summary>
<code>request_button</code> in <code>demos/button_events.cpp</code> sets the same ones, but on <code>request.config</code>. Here you fill a <code>gpio_v2_line_config</code> of your own and pass it to <code>request_line</code>. <code>debounce.count()</code> is the number of microseconds; <code>static_cast&lt;std::uint32_t&gt;(...)</code> gives it the type of the field. A cast checks nothing. That the number fits is the work of the check above it.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 03
pi@sentinel:~/course/code $ SAN=1 ./check.sh 03
```

The tests need no hardware and never touch a real pin. The test program brings its own `ioctl` and plays the kernel, so it can look at your request and tell you what is wrong with it:

```text
  FAIL  TODO 7: GpioInput asks for pull-up, active-low, both edges and debounce
        ACTIVE_LOW is missing: pressed and released would be swapped
```

The lab is finished when both commands end with `16/16 passed`. If the second one stops before the tests, with a message about Valgrind, module 01, lesson 6, has a table for that.

## On the bench

Now the real kernel and the real circuit, with *your* header. `check.sh` builds in a folder of its own, so bring `build/m03` up to date first:

```text
pi@sentinel:~/course/code $ cmake --build build/m03 -j2
pi@sentinel:~/course/code $ ./build/m03/lab_bench_check
```

Expected on the Pi: red, yellow and green light up in turn. Then each press lights one LED for as long as you hold the button, and the next press takes the next LED. When you let go, the program prints how long you held it, such as `held for 213 ms`. After five quiet seconds it ends with `all off`. A held button is not quiet: the five seconds begin when you let go. And if you hold the button already when the program asks for the pin, that press doesn't count: the first one it takes is your next.

If the tests pass and the board stays dark, go to the table "Nothing lights up" in lesson 3 and begin with `gpioset`. If the folder `build/m03` is missing, make it again with `cmake -S m03-gpio -B build/m03`.

> **Pi 4B limit:** `bench_check` never has more than one LED on, so one pin gives 4 mA and the others nothing. Even with all three on, your 330 Ω resistors keep each pin below 8 mA, and the whole board near 11 mA of the allowed 50.

## Stretch goals

- Go to `~/bench` and compile your `crossing.cpp` from the tutorial with `-I ~/course/code/m03-gpio/lab/starter/include` *before* the other `-I`. It then runs on your own header.
- Write a program that tells a short press from a long one (over 800 ms), using `timestamp_ns`. Test the decision with invented events before you try it with your finger.
- Run `lab_bench_check` while `gpiomon` from lesson 6 is watching GPIO23 in a second terminal. Predict the message first.
