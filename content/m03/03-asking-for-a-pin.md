# Asking the kernel for a pin: ioctl and /dev/gpiochip0

**Where we are.** In lesson 2 `gpioset` lit your LEDs. You know from module 01 that a program can't touch hardware by itself: it has to ask the kernel, through a descriptor. So `gpioset` must have opened something and asked something. This lesson does the same in C++.

## The reception desk

Think of a hotel. You don't walk in and pick a room. You go to the reception desk, fill in a form, and get a key. The key opens one room, nobody else gets that room, and when you hand the key back, the room is free again.

- The desk is the file `/dev/gpiochip0`.
- The form is a struct.
- The key is a new descriptor.

## A file that is not a file

`/dev/gpiochip0` looks like a file. You open it like a file, and `ls -l` shows it. But there are no bytes stored in it. Behind the name is a piece of the kernel, a driver.

> **Key term — character device:** a name under `/dev` that leads to a driver instead of to stored data. `open` works as usual. What else works depends on the device.

> **Key term — line:** the kernel's word for one GPIO pin. The kernel groups lines into **chips**. On the Pi 4B, all pins of the header belong to `gpiochip0`, and line 17 is GPIO17.

Older tutorials use files under `/sys/class/gpio`. That way is gone from current Raspberry Pi OS. It also had no owner for a pin: two programs could switch the same one without noticing.

## ioctl, the call for everything else

`read` and `write` move bytes. But "give me line 17 as an output" is not a stream of bytes. For such requests there is one more system call:

```text
 ioctl( fd ,  COMMAND ,  &form )
        |        |          |
        |        |          a struct: the kernel reads it,
        |        |          and may write answers into it
        |        what you want, a constant from a header
        whom you ask
```

It returns -1 and sets `errno` when it fails, as you know it. The commands and structs for pins are in `<linux/gpio.h>`. We use version 2 of this interface; all its names contain `V2` or `v2`.

> **Coming from C#:** The compiler does not check that the struct fits the command. `ioctl` takes any pointer. If you pass the wrong struct, the kernel reads the wrong bytes, and you get `EINVAL` ("Invalid argument") or nonsense. Keep each command and its struct side by side.

Here are the three pairs of this module:

| Command | Ask whom | Struct |
|---|---|---|
| `GPIO_V2_GET_LINE_IOCTL` | the chip | `gpio_v2_line_request` |
| `GPIO_V2_LINE_SET_VALUES_IOCTL` | the line | `gpio_v2_line_values` |
| `GPIO_V2_LINE_GET_VALUES_IOCTL` | the line | `gpio_v2_line_values` |

## The form for a line

One request can ask for up to 64 lines at once. We always ask for one. These are the fields we fill in:

| Field | For the red LED | Meaning |
|---|---|---|
| `offsets[0]` | 17 | which line: the first one of our request |
| `num_lines` | 1 | how many lines we ask for |
| `consumer` | `"blink"` | our name, shown by `gpioinfo` |
| `config.flags` | `GPIO_V2_LINE_FLAG_OUTPUT` | what we want to do with it |
| `fd` | (filled in by the kernel) | the key: a new descriptor |

Everything else must be zero. The struct has spare fields for the future, and the kernel refuses the form if there is rubbish in them. The two braces in `gpio_v2_line_request request{};` set every field to zero.

`config` is a struct inside the struct, of type `gpio_v2_line_config`. It holds the `flags`, and room for extra settings that lesson 4 needs. You can also fill in such a config separately and copy it into the form in one go: `request.config = config;`. In the header you will see field types such as `__u32` and `__u64`. They are the kernel's own names for `std::uint32_t` and `std::uint64_t`.

`consumer` is a plain array of 32 `char`, not a `std::string`. `std::string_view::copy(target, count)` copies at most `count` characters into it. We allow one less than the array's size, so a zero remains at the end. C code recognises the end of a text by that zero.

## The values: bits and mask

To switch a line, you send a `gpio_v2_line_values`. It has two whole numbers, and each is used as a row of 64 little switches, one for each line of the request. Such a switch is a **bit**.

- `mask` says *which lines I am talking about*.
- `bits` says *what they should be*.

Our request has one line, so only the first switch counts. A number with only the first switch on is 1. So the mask is always 1, and `bits` is 1 for on and 0 for off. Module 04 explains bits properly; for one line, this is enough.

Reading a line back uses the same struct with `GPIO_V2_LINE_GET_VALUES_IOCTL`. You set `mask` to 1 before the call, and the kernel fills in `bits`. `values.bits & 1` looks at the first switch only: the result is 1 if it is on, and 0 if not.

> **Common mistake:** Forgetting the mask. With `values{}` it is 0, which means "none of my lines". The LED does not react, and the kernel answers `EINVAL`. If you don't check the result of `ioctl`, you will look for the fault on the breadboard.

## See it in C++

`demos/blink.cpp` has no library between itself and the kernel, except your two headers from module 02:

```cpp
// Blinks the red LED with nothing between us and the kernel: open, ioctl, close.
#include <fcntl.h>
#include <linux/gpio.h>
#include <sys/ioctl.h>
#include <chrono>
#include <iostream>
#include <string_view>
#include <system_error>
#include <thread>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

int main() {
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

- `open(..., O_RDWR | O_CLOEXEC)`: the `|` joins two flags into one number. Each flag is one switch in the row, and the result has both switched on. `O_CLOEXEC` means: if this program ever starts another one, don't pass this descriptor on.
- `ioctl(chip.get(), GPIO_V2_GET_LINE_IOCTL, &request)` hands in the form. `&request` is the address of the struct, so the kernel can write into it.
- `const nk::UniqueFd red(request.fd);` The kernel's answer is a plain number in a struct. At this moment nobody owns it. We give it an owner in the very next line.
- There are now two descriptors. The chip is the desk, and the line is the key. Once you have the key, you may leave the desk: closing `chip` does not affect `red`.
- After the last turn of the loop, the LED is off. Then the two destructors close both descriptors, and the line is free again.

## Run it

Expected on the Pi, while the red LED blinks five times:

```text
pi@sentinel:~/course/code $ ./build/m03/blink
chip is descriptor 3, GPIO17 is descriptor 4
ten changes, and the last one was off
```

On a computer without GPIO, the first `open` fails, and your `throw_errno` says so:

```text
blink: open /dev/gpiochip0: No such file or directory
```

Now make it fail on purpose. Keep the pin busy with `gpioset -c gpiochip0 17=1` in one terminal, and start `blink` in a second one. Expected on the Pi:

```text
blink: request GPIO17: Device or resource busy
```

The key is already given out. This is the ownership idea of module 02 once more, enforced by the kernel, and between two programs.

> **Pi 4B limit:** Each change of the LED is one system call, and Linux decides when your program gets its next turn. An LED does not mind. Linux is not a real-time system: after a `sleep_for` of 300 ms you may wake up a little later, never earlier. Work that needs exact microseconds does not belong in a loop like this one.

> **On the bench:** While `blink` or `gpioset` runs, type `gpioinfo -c gpiochip0 17` in a second terminal. The line for GPIO17 shows it as an output and names its consumer. That is the text from your form. Then run `strace -e trace=openat,ioctl,close ./build/m03/blink` and find the desk, the form and the key.

## Check yourself

1. After the request, you close the chip's descriptor. Can you still switch the LED?

<details><summary>Answer</summary>Yes. The line has its own descriptor. The chip was only needed to ask for it. The lab uses this: it closes the chip at once.</details>

2. `gpio_v2_line_request request;` without the braces compiles. Why is it a bug?

<details><summary>Answer</summary>The fields then hold whatever was in memory before. The kernel finds rubbish in fields that must be zero and answers <code>EINVAL</code>. Worse, it may work today and fail tomorrow.</details>

3. Your program crashes in the middle of blinking. Does GPIO17 stay reserved for ever?

<details><summary>Answer</summary>No. When a process ends, the kernel closes its descriptors, and the line is free again. But nobody switched the LED off first, so you can't rely on it being dark.</details>

## Recap

- `/dev/gpiochip0` is a character device. You open it, and ask with `ioctl`: descriptor, command, struct.
- A line request returns a new descriptor. It owns the pin until it is closed.
- Set the struct to zero with `{}`, and never forget `mask = 1`.

Your program can talk now. It cannot listen yet. The button is waiting at GPIO23.
