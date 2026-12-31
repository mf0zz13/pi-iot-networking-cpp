# Read it strictly

**Where we are.** Lesson 4 turned four numbers into one. But your programs get addresses as text: from the command line, from a file, one day from a stranger. Somebody has to read `"192.168.1.50"` and say what it means, or that it means nothing. This lesson is about the second half of that sentence.

## The ticket inspector

An inspector on a train has two jobs. He has to let valid tickets pass, and he has to stop the others. If he only does the first, everybody is happy, and nobody notices that he does half of his work.

A reader of text is the same. If it accepts every good address, it looks finished. Whether it refuses the bad ones shows only when somebody tries.

> **Key term — parsing:** turning text or bytes into values, and refusing what doesn't follow the rules. You did it with bytes in module 04.

## Digit by digit

You read a number from left to right. Take what you have times ten, and add the new digit:

| Next character | Value so far | Then |
|---|---|---|
| `1` | 1 | go on |
| `6` | 16 | go on |
| `8` | 168 | go on |
| `.` | 168 | not a digit: the number ends here |

A character is a number too (module 04, lesson 9). The digits stand one behind the other, so `'7' - '0'` is 7.

## Four ways to be careless

**1. Checking the limit too late.** A part may be 255 at most. If you check after the last digit, a long number has overflowed before. A `std::uint32_t` starts again from 0 after 4294967295. So `4294967297` turns into 1, and 1 looks harmless. Check after **every** digit. Then the value never gets large enough to overflow.

**2. No digit at all.** With an empty text the loop never runs, and the value is still 0 from the start. Nobody typed that 0. Count your digits.

**3. Characters that are left over.** In `12x` the number ends at the `x`. Is that wrong? The function that reads one number can't know: in `192.168`, a dot is just as left over. So it hands the rest back, and whoever reads the *whole* address has to make sure that nothing is left at the end.

**4. A leading zero.** `010` looks like ten. But there is an old habit, from C, of reading numbers with a leading zero in base 8. Then `010` is eight. Look at what `ping` makes of `0177`:

```text
$ ping -c 1 0177.0.0.1
PING 0177.0.0.1 (127.0.0.1) 56(84) bytes of data.
```

You typed 177, and it went to 127, because `177` in base 8 is 127. And `127.0.0.1` is the machine itself (lesson 4). Now imagine two programs. The first checks the address: "177, so not myself, allowed". The second connects, and lands on its own machine, behind the door that the first one was guarding. An attacker walks through between them. A strict reader has no such gap: a number with more than one digit doesn't begin with 0.

## See it in C++

`demos/careless.cpp` reads one part of an address, and makes all four mistakes:

```cpp
// Reads one part of an address the careless way, and shows what gets through.
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>

// Digit by digit: ten times what we have, plus the new digit. The rest is wrong on purpose.
std::string careless(std::string_view text) {
  std::uint32_t value = 0;
  for (const char c : text) {
    if (c < '0' || c > '9') break;
    value = value * 10 + static_cast<std::uint32_t>(c - '0');
  }
  if (value > 255) return "refused";   // too late: by now the number may have wrapped round
  return std::to_string(value);
}

struct Example {
  std::string_view text;
  std::string_view right;
};

int main() {
  std::cout << "text          careless   right\n";
  for (const Example& e : {Example{"168", "168"}, Example{"256", "refused"}, Example{"4294967297", "refused"},
                           Example{"010", "refused"}, Example{"", "refused"}, Example{"12x", "12, and x is left"}}) {
    const std::string quoted = '"' + std::string(e.text) + '"';
    std::cout << std::left << std::setw(14) << quoted << std::setw(11) << careless(e.text) << e.right << "\n";
  }
}
```

- `for (const char c : text)` and the first `if` are fine. The loop stops at the first character that is no digit.
- `if (value > 255)` stands behind the loop. That is mistake 1.
- `break` leaves no trace. Afterwards nobody knows whether the text was finished, and that is mistake 3. The mistakes 2 and 4 are things that the function doesn't even ask.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m06/careless
text          careless   right
"168"         168        168
"256"         refused    refused
"4294967297"  1          refused
"010"         10         refused
""            0          refused
"12x"         12         12, and x is left
```

The first two lines are what most people test. Both are right.

## Moving along a text

In the lab you write a strict reader that hands back the rest. `std::string_view` from module 02 is made for it. It borrows the text, and you can shorten it from the front without copying a character:

```cpp
std::string_view text = "eth0:up";
text.starts_with("eth0");   // true
text.remove_prefix(5);      // text is now "up"
text.empty();               // false: two characters are left
```

If a function takes such a view **by reference**, as `std::string_view& text`, it can move the caller's view along. The next function goes on where this one stopped:

```text
 "192.168.1.50"    read a number  -> 192
 ".168.1.50"       take the dot
 "168.1.50"        read a number  -> 168
 ".1.50"           ...
 ""                nothing left: good
```

All these lines are the same variable at different times. The function shortens the view of its **caller**, so when it returns, the caller's `text` begins behind the number. Nobody has to hand back a position.

A view knows its length, and nothing marks its end. Behind it more characters may follow that belong to something else. So compare with `text.size()` **before** you look at a character.

What should the reader return for a bad text? Not an exception. A typing mistake is an ordinary event, and not a breakdown. A `std::optional` says exactly that: here is a number, or there is none.

> **Coming from C#:** This is `IPAddress.TryParse`, with one difference. The .NET version also accepts other spellings, and reads `"1"` as the address `0.0.0.1`. Ours refuses that. The stricter the reader at the door, the less the rest of the program has to think about.

> **Common mistake:** Using `std::stoi` for this. It skips spaces, accepts a plus or a minus, and stops at the first strange character without telling you. `std::from_chars` from module 01 is much better: it reports an overflow, and where it stopped. The leading zero is still yours to catch.

> **Pi 4B limit:** A PC with a monitor shows you what a wrong address does. Your Pi will stand in a cupboard, and take its server's address from a file. If the reader lets `10.0.0.300` through in some twisted form, the device calls a stranger for months. It is cheaper to refuse at the start, and light the red LED.

> **On the bench:** Try `ping -c 1 127.1` and `ping -c 1 0x7f.1` on the Pi. Both go to 127.0.0.1. `ping` accepts more spellings than you would like.

## Check yourself

1. A colleague's check is `if (value > 255)` behind the loop, and `value` is a `std::uint64_t`. Is the problem solved?

<details><summary>Answer</summary>Only moved. The text now needs about twenty digits to overflow. Whoever wants to get through types twenty digits. A check after every digit works for any length.</details>

2. Which of these are clean parts of an address: `0`, `00`, `7`, `07`, `255`?

<details><summary>Answer</summary><code>0</code>, <code>7</code> and <code>255</code>. A single zero is a fine number. <code>00</code> and <code>07</code> have more than one digit and begin with 0.</details>

3. Your address reader accepts `1.2.3.4` and refuses `1.2.3`. Which test is missing?

<details><summary>Answer</summary>At least the one with something left over: <code>1.2.3.4.5</code> or <code>1.2.3.4x</code>. Then an empty part, <code>1..3.4</code>, a part above 255, and a leading zero.</details>

## Recap

- A reader has two duties: accept what is right, and refuse the rest.
- Check the limit after every digit, count the digits, refuse leading zeros, and look at what is left over.
- Pass the view by reference, and the next step continues where the last one stopped.

You have a clean number now. Next the Pi asks it the question that decides over every packet: is that near, or far?
