# Asking the kernel for a pin: ioctl

**Where we are.** In lesson 3 `gpioset` lit your LEDs. You know from module 01 that a program can't touch hardware by itself: it has to ask the kernel, through a descriptor. So `gpioset` must have opened something and asked something. This lesson does the same in C++.

## The reception desk

Think of a hotel. You don't walk in and pick a room. You go to the reception desk, fill in a form, and get a key. The key opens one room, and nobody else gets that room. When you hand the key back, the room is free again.

- The desk is the file `/dev/gpiochip0`.
- The form is a struct.
- The key is a new descriptor.

`/dev/gpiochip0` looks like a file. `ls -l` shows it, and `open` opens it. But no bytes are stored in it. Behind the name is a piece of the kernel, a driver.

> **Key term — character device:** a name under `/dev` that leads to a driver and not to stored data. `open` works as usual. What else works depends on the device.

> **Key term — line:** the kernel's word for one GPIO pin. The kernel groups lines into **chips**. On the Pi 4B, all pins of the header belong to `gpiochip0`, and line 17 is GPIO17.

Older tutorials write to files under `/sys/class/gpio`. You may still find that folder on your Pi, kept for old programs. Don't build on it: no program owns a pin there, so two of them can switch the same one without noticing.

## One call for everything else

`read` and `write` move bytes. But "give me line 17 as an output" is not a stream of bytes. For such requests there is one more system call:

```text
 ioctl( fd ,  COMMAND ,  &form )
        |        |          |
        |        |          a struct: the kernel reads it,
        |        |          and may write answers into it
        |        what you want, a constant from a header
        whom you ask
```

It returns -1 and sets `errno` when it fails, as you know it. The commands and structs for pins are in `<linux/gpio.h>`. We use version 2 of this interface, so all the names contain `V2` or `v2`. This module needs three pairs:

| Command | Ask whom | Struct |
|---|---|---|
| `GPIO_V2_GET_LINE_IOCTL` | the chip | `gpio_v2_line_request` |
| `GPIO_V2_LINE_SET_VALUES_IOCTL` | the line | `gpio_v2_line_values` |
| `GPIO_V2_LINE_GET_VALUES_IOCTL` | the line | `gpio_v2_line_values` |

> **Coming from C#:** The compiler does not check that the struct fits the command. `ioctl` takes any pointer. If you pass the wrong struct, the kernel reads the wrong bytes, and you get `EINVAL` ("Invalid argument") or nonsense. Keep each command and its struct side by side.

## The form

One request can ask for up to 64 lines at once. We always ask for one. These are the fields we fill in:

| Field | For the red LED | Meaning |
|---|---|---|
| `offsets[0]` | 17 | which line: the first one of our request |
| `num_lines` | 1 | how many lines we ask for |
| `consumer` | `"blink"` | our name, shown by `gpioinfo` |
| `config.flags` | `GPIO_V2_LINE_FLAG_OUTPUT` | what we want to do with it |
| `fd` | (filled in by the kernel) | the key: a new descriptor |

Everything else must be zero. The struct has spare fields for the future, and the kernel refuses the form if there is rubbish in them. The two braces in `gpio_v2_line_request request{};` set every field to zero.

`config` is a struct inside the struct, of type `gpio_v2_line_config`. You can also fill one in separately and copy it into the form in one go: `request.config = config;`. In the header you will see field types such as `__u32` and `__u64`. They are the kernel's own unsigned types with 32 and 64 bits, exactly as wide as `std::uint32_t` and `std::uint64_t`. (The compiler may still treat them as different types.)

## The values: which lines, and what

To switch a line, you send a `gpio_v2_line_values`. It has two whole numbers, and each is used as a row of 64 little switches, one for each line of the request. Such a switch is a **bit**.

- `mask` says *which lines I am talking about*.
- `bits` says *what they should be*.

Our request has one line, so only the first switch counts. A number with only the first switch on is 1. So the mask is always 1, and `bits` is 1 for on and 0 for off. Module 04 explains bits properly; for one line, this is enough.

Reading a line back uses the same struct with `GPIO_V2_LINE_GET_VALUES_IOCTL`. You set `mask` to 1 before the call, and the kernel fills in `bits`. `values.bits & 1` looks at the first switch only: the result is 1 if it is on, and 0 if not.

> **Common mistake:** Forgetting the mask. With `values{}` it is 0, which means "none of my lines". The kernel answers -1 with `EINVAL`, and the LED does not react. If you don't check the result of `ioctl`, you will look for the fault on the breadboard. **Remember:** no mask, no line.

## See it in C++

`demos/blink.cpp` has nothing between itself and the kernel, except your two headers from module 02:

```cpp
// Blinks the red LED with nothing between us and the kernel: open, ioctl, close.
#include <fcntl.h>
#include <linux/gpio.h>
#include <sys/ioctl.h>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string_view>
#include <system_error>
#include <thread>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

// NK_SIM=1 means: keep away from real pins. This program has no pretend ones, so it has to stop.
bool simulated() {
  const char* value = std::getenv("NK_SIM");
  return value != nullptr && std::string_view(value) == "1";
}

int main() {
  if (simulated()) {
    std::cerr << "blink: NK_SIM=1 is set, and this program needs real pins\n";
    return 2;
  }
  try {
    // 1. Open the chip. This gives us somebody to ask, not a pin.
    const nk::UniqueFd chip(open("/dev/gpiochip0", O_RDWR | O_CLOEXEC));
    if (!chip) nk::throw_errno("open /dev/gpiochip0");

    // 2. Fill in the form, and ask for one line.
    gpio_v2_line_request request{};  // {} sets every field to zero, the unused ones too
    request.offsets[0] = 17;
    request.num_lines = 1;
    request.config.flags = GPIO_V2_LINE_FLAG_OUTPUT;
    constexpr std::string_view name = "blink";
    name.copy(request.consumer, sizeof request.consumer - 1);
    if (ioctl(chip.get(), GPIO_V2_GET_LINE_IOCTL, &request) < 0) nk::throw_errno("request GPIO17");

    // 3. The kernel wrote a new descriptor into the form. It stands for our line.
    const nk::UniqueFd red(request.fd);
    std::cout << "chip is descriptor " << chip.get() << ", GPIO17 is descriptor " << red.get()
              << "\n";

    // 4. Use the line.
    for (int i = 0; i < 10; ++i) {
      gpio_v2_line_values values{};
      values.mask = 1;                    // "I am talking about the first line of my request"
      values.bits = (i % 2 == 0) ? 1 : 0;  // "and it should be this"
      if (ioctl(red.get(), GPIO_V2_LINE_SET_VALUES_IOCTL, &values) < 0) nk::throw_errno("set GPIO17");
      std::this_thread::sleep_for(std::chrono::milliseconds(300));
    }
    std::cout << "ten changes, and the last one was off\n";
  } catch (const std::system_error& e) {
    std::cerr << "blink: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
```

- `simulated()` is the check from lesson 3.
- `O_RDWR | O_CLOEXEC`: the `|` joins two flags into one number. Each flag is one switch in the row, and the result has both switched on. `O_RDWR` opens for reading and writing, where `O_RDONLY` in module 01 was for reading only. It is about the file, and not about the pin: whether a pin is an input or an output, you say in the form. `O_CLOEXEC` means: if this program ever starts another one, don't pass this descriptor on.
- `consumer` is a plain array of 32 `char`, not a `std::string`. `name.copy(target, count)` copies at most `count` characters into it. We allow one less than the array's size, so a zero remains at the end. C code recognises the end of a text by that zero.
- `&request` is the address of the struct, so the kernel can write its answer into it.
- `const nk::UniqueFd red(request.fd);` The answer is a plain number in a struct, and at this moment nobody owns it. We give it an owner in the very next line.
- There are now two descriptors. The chip is the desk, and the line is the key. Once you have the key, you may leave the desk: closing `chip` does not affect `red`.

After the last turn of the loop, the LED is off. Then the two destructors close both descriptors, and the line is free again.

## Run it

Expected on the Pi, while the red LED blinks five times:

```text
pi@sentinel:~/course/code $ ./build/m03/blink
chip is descriptor 3, GPIO17 is descriptor 4
ten changes, and the last one was off
```

Now make it fail on purpose. Keep the pin busy with `gpioset -c gpiochip0 17=1` in one terminal, and start `blink` in a second one. Log in there too, and type `cd ~/course/code` first. Expected on the Pi:

```text
blink: request GPIO17: Device or resource busy
```

The key is already given out. This is module 02's ownership once more, enforced by the kernel, and between two programs. If a program of yours crashes, nothing stays locked: the kernel closes its descriptors, and the pin is free. Only the LED may stay lit, because nobody put it out.

> **Pi 4B limit:** Each change of the LED is one system call, and Linux decides when your program gets its next turn. After a `sleep_for` of 300 ms you may wake up a little later, never earlier. Linux is not a **real-time** system: it doesn't promise how much later. An LED does not mind. Work that needs exact microseconds does not belong in a loop like this one.

> **On the bench:** While `gpioset` holds the pin, type `gpioinfo -c gpiochip0 17` in a second terminal. The line shows GPIO17 as an output, and its consumer: the text from the form. Then stop `gpioset` with Ctrl-C, or `blink` gets no key. Now run `strace -e trace=openat,ioctl,close ./build/m03/blink`, and find the desk, the form and the key.

## Check yourself

1. After the request, you close the chip's descriptor. Can you still switch the LED?

<details><summary>Answer</summary>Yes. The line has its own descriptor. The chip was only needed to ask for it. The lab uses this: it closes the chip at once.</details>

2. `gpio_v2_line_request request;` without the braces compiles. Why is it a bug?

<details><summary>Answer</summary>The fields then hold whatever was in memory before. The kernel finds rubbish in fields that must be zero and answers <code>EINVAL</code>. Worse, it may work today and fail tomorrow.</details>

3. A program sets `values.bits = 1` and nothing else, and doesn't check the `ioctl`. What do you see on the board, and what does the kernel say?

<details><summary>Answer</summary>The LED doesn't react. The kernel has refused the call with <code>EINVAL</code>, because the mask names no line, but nobody has read its answer.</details>

## Recap

- `/dev/gpiochip0` is a character device. You open it, and ask with `ioctl`: descriptor, command, struct.
- A line request returns a new descriptor. It owns the pin until it is closed.
- Set the struct to zero with `{}`, and never forget `mask = 1`.

Your program can talk now. It can't listen yet. The button is waiting at GPIO23.
