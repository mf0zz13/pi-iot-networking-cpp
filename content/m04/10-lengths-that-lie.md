# Lengths that lie

**Where we are.** You can write a message field by field, and look at the result in a dump. All fields had a fixed size, and all bytes were there. A name can be short or long, so the message has to say how long it is. Then your program does what a stranger tells it. This lesson is about the moment before it does.

## Five bytes follow

The usual way is to send the length first, and then the text:

```text
  05   70  6f  72  63  68
  |    '-------------------  p o r c h
  '--- 5 bytes follow
```

What does the length count? `porch` has five letters and five bytes, so you can't tell. An `é` shows it. From lesson 9 you know that it is one letter and two bytes:

```text
  02   c3  a9
  |    '-----  é
  '--- 2 bytes follow, for 1 letter
```

**The length counts bytes, not letters.** The receiver has to know how many bytes to take, before it knows what they mean. In C++, `name.size()` counts bytes too, so it is the right number to send. And because our length is a single byte, a name can have at most 255 **bytes**. That may be fewer than 255 letters.

When you decode this on paper, a finger moves along the bytes. In code, the finger is a variable called `position`. Each read does three things, **in this order**:

1. Are there enough bytes left? If not, refuse.
2. Take the bytes.
3. Move the position.

> **Key term — bounds check:** testing that a position lies inside the data **before** you use it. In C++ nobody does this for you.

What if the message says `ff`, 255 bytes, and only five follow? Without step 1, the program reads past the end of its data. That is undefined behaviour (module 01). It may crash. It may also read 250 bytes of whatever comes next in its memory, and call it a name. If it sends that name back, it hands its memory to a stranger. A famous hole in the internet's security software was exactly this: "please repeat these 60,000 bytes", in a message that contained one.

## The check that wraps

Step 1 looks harmless. Here are four ways to write it. `size` is the length of the whole message:

| Check | Refuse if | |
|---|---|---|
| A | `position + length > size` | what most people write first |
| B | `size - length < position` | looks clever |
| C | `length >= size - position` | looks careful |
| D | `length > size - position` | the one we use |

In mathematics, A, B and D are the same. But a `std::size_t` has no numbers below 0, and it has a largest one. One step past either end, it goes on at the other end, like the counter with four wheels in lesson 5. If a stranger chooses `length`, it can be one for which the sum or the difference wraps.

In D, `size - position` can't wrap. `position` is never larger than `size`, because only your own code moves it, and only after a check. That is `remaining`, the number of bytes that are left. **Remember:** compare the length with what remains, never with a sum.

Try it with your finger on `05 70 6f 72 63 68`. After the length byte, `position` is 1 and five bytes remain. 5 is not more than 5, so you take the name and move on by 5, to position 6. With `ff` in front, 255 is more than 5. You refuse, and your finger stays at position 1.

A refusal concerns only this one read. The finger hasn't moved, so all five bytes are still there. If the program then asks for something shorter, that read works, and starts at the same position.

```visual
file: finger-moves.html
caption: The same five letters, once with an honest length and once with a lie.
text: The message is a row of six cards at the positions 0 to 5: the length byte, and then 70 6f 72 63 68, which is porch as text. Behind it, at position 6, begins memory that is not ours. A finger under the cards stands at the present position. Fields show what the program knows: position, remaining, length, name, and the result of the check. You choose the length byte.
  At the start, both times: position 0, and 6 bytes remain.
  With 05, step 1: the length is 5. The finger moves to position 1, and 5 bytes remain.
  Step 2, check: is 5 more than 5? No, so accept. A bracket for the 5 promised bytes ends exactly at the last card.
  Step 3, take: the five bytes become the name porch. The finger has not moved yet.
  Step 4, move: the finger goes to position 6, behind the last byte, and 0 bytes remain.
  With ff, step 1: the length is 255. The finger moves to position 1, and 5 bytes remain.
  Step 2, check: is 255 more than 5? Yes, so refuse with a ParseError. The bracket for the 255 promised bytes runs on past the last card, into memory that is not ours. Nothing is taken, there is no name, and the finger stays at position 1.
```

## Whose mistake is it?

"Refuse" means: throw an exception. There is no sensible name to return. But two different things can go wrong here, and they deserve different types:

- **The data is damaged.** It comes from outside, and your program is fine. We throw a `ParseError`, a type of our own, built on `std::runtime_error` from module 02.
- **The caller asked for something impossible,** such as a name of 300 bytes with a length of one byte. That is a mistake in a program, or in what its user typed. C++ has `std::invalid_argument` for it, in `<stdexcept>`.

The difference matters to whoever catches them. A damaged message is an ordinary event: ignore it, and wait for the next one. An impossible argument has to be repaired by a person.

## See it in C++

```cpp
// A name with its length in front, and messages that lie about that length.
//   length_lies          five tries
//   length_lies checks   four ways to write the check, side by side
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// The data from outside is damaged. Nothing is wrong with this program.
struct ParseError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// One byte for the length, counted in bytes, and then the bytes of the name.
std::vector<std::uint8_t> encode_name(std::string_view name) {
  if (name.size() > 255) throw std::invalid_argument("a name has at most 255 bytes");
  std::vector<std::uint8_t> message{static_cast<std::uint8_t>(name.size())};
  for (const char c : name) message.push_back(static_cast<std::uint8_t>(c));
  return message;
}

std::string decode_name(std::span<const std::uint8_t> message) {
  if (message.empty()) throw ParseError("no length byte");
  const std::size_t length = message[0];
  const std::size_t position = 1;  // the length byte has been read

  const std::size_t remaining = message.size() - position;
  if (length > remaining) {
    throw ParseError(std::to_string(length) + " bytes promised, " +
                     std::to_string(remaining) + " left");
  }
  const std::span<const std::uint8_t> text = message.subspan(position, length);
  return std::string(text.begin(), text.end());
}

void try_message(const std::string& what, const std::vector<std::uint8_t>& message) {
  std::cout << std::left << std::setw(9) << what;
  try {
    const std::string name = decode_name(message);
    std::cout << "name '" << name << "'\n";
  } catch (const ParseError& e) {
    std::cout << "refused: " << e.what() << "\n";
  }
}

// 6 bytes, and one has been read: 5 are left. What does each check say to a length?
void compare_checks() {
  const std::size_t size = 6;
  const std::size_t position = 1;
  const std::size_t huge = static_cast<std::size_t>(-1);  // the largest number of this type
  const auto say = [](bool refused) { return refused ? "refuse" : "accept"; };
  std::cout << "              length   A        B        C        D\n";
  for (const std::size_t length : {std::size_t{5}, std::size_t{6}, std::size_t{7}, huge}) {
    const bool a = position + length > size;
    const bool b = size - length < position;
    const bool c = length >= size - position;
    const bool d = length > size - position;
    std::cout << std::setw(20) << length << "   " << say(a) << "   " << say(b) << "   " << say(c)
              << "   " << say(d) << "\n";
  }
}

int main(int argc, char** argv) {
  if (argc == 2 && std::string_view(argv[1]) == "checks") {
    compare_checks();
    return 0;
  }
  try_message("honest", encode_name("porch"));
  try_message("cut off", {0x05, 'p', 'o'});
  try_message("lying", {0xFF, 'p', 'o', 'r', 'c', 'h'});
  try_message("empty", {});
  try {
    encode_name(std::string(300, 'x'));
  } catch (const std::invalid_argument& e) {
    std::cout << "too long " << e.what() << "\n";
  }
  return 0;
}
```

- `struct ParseError : std::runtime_error` makes a type of our own that a `catch` can tell from others. The line `using std::runtime_error::runtime_error;` takes over its constructors, so `ParseError("text")` works, and `what()` too.
- `encode_name` checks as well. Without that line, the cast would cut the length 300 down to 44 (`0x12c` becomes `0x2c`), and our own program would send the lie.
- `message.subspan(position, length)` is a view of a part: start at `position`, take `length` elements. It is `first(n)` from module 02 with a starting point. It **checks nothing**. The `if` above it is the only protection.
- `static_cast<std::size_t>(-1)` is the pattern of −1 read without a sign: all ones, the largest number there is.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m04/length_lies
honest   name 'porch'
cut off  refused: 5 bytes promised, 2 left
lying    refused: 255 bytes promised, 5 left
empty    refused: no length byte
too long a name has at most 255 bytes
pi@sentinel:~/course/code $ ./build/m04/length_lies checks
              length   A        B        C        D
                   5   accept   accept   refuse   accept
                   6   refuse   refuse   refuse   refuse
                   7   refuse   accept   refuse   refuse
18446744073709551615   accept   accept   refuse   refuse
```

In the table, `position` is 1 and `size` is 6, so five bytes are left. The right answers are: accept 5, refuse all the others.

- **A** accepts the largest number. 1 + 18446744073709551615 starts again at 0, and 0 is not more than 6.
- **B** fails even earlier, at 7: 6 − 7 wraps to an enormous number.
- **C** never reads too far. But it refuses 5, a name that ends exactly where the message ends. That name is fine.
- **D** is right in every row.

With a length of one byte, A would never have failed, because 255 can't make the sum wrap. It waits for the first format with a length of 64 bits, or for the first caller who passes on any number at all.

> **Common mistake:** Moving first and checking later. If `position` has passed the end, `size - position` wraps as well, to an enormous number, and from then on D accepts nearly every length too. A refused read must leave the position where it was.

> **Coming from C#:** There, an index past the end throws, and `new Span<byte>(…).Slice(1, 255)` does too. C++'s `std::span` has the same shape and none of the checks. The habits from C# are right. The safety net is missing.

## One check, not twenty

`decode_name` needs two checks for two fields. A real message has twenty fields, and one day somebody forgets one. So in the lab you put the check into **one place**, a class called `ByteReader`. It owns the position, and every read goes through one function, `bytes(n)`. Its partner `ByteWriter` builds messages:

| `ByteWriter` | `ByteReader` |
|---|---|
| owns bytes that grow | looks at bytes that others own |
| `u8` `u16` `u32` `u64` append a number, big-endian | the same names read one back |
| `bytes` and `text` append what they are given | `bytes(n)` gives a view of the next n bytes |
| | throws `ParseError` past the end |

`u16` is short for "unsigned, 16 bits". The reader only looks at the data, so the rule from module 02 holds: the bytes must live as long as the reader and its views.

> **Pi 4B limit:** From module 07 on, your Pi hangs on a network, and anybody there can send it bytes. A device on a porch runs for years, with nobody watching. One forgotten check is enough to stop it, or to open it.

> **On the bench:** Make a short message by hand and dump it: `printf '\x03ok' | od -A x -t x1z`. Say what `decode_name` would do with it, before you look at question 1.

## Check yourself

1. A message is `03 6f 6b`. The first byte is a length. What should the reader do?

<details><summary>Answer</summary>Refuse it with a <code>ParseError</code>. Three bytes are promised and two are left. Returning <code>ok</code> would hide the damage.</details>

2. In the lab you write `sign_extend(value, bits)`, which reads the lowest `bits` bits of a 32-bit value as a signed number (lesson 5). Somebody calls it with a width of 40. `ParseError` or `std::invalid_argument`?

<details><summary>Answer</summary><code>std::invalid_argument</code>. The width 40 stands in somebody's program. No message from outside is to blame.</details>

3. `size` is 10, `position` is 10, `length` is 0. What does check D say, and is it right?

<details><summary>Answer</summary>0 &gt; 0 is false, so it accepts. That is right: an empty name at the very end of a message is legal, and no byte is read.</details>

## Recap

- A length counts bytes. Check, then take, then move. A refused read moves nothing.
- Compare the length with what remains. Sums and differences with a stranger's number can wrap.
- `ParseError`: the data is damaged. `std::invalid_argument`: the caller asked for something impossible.

In the tutorial you write a program that does what your sheet did by pencil, and shows the lamps on the breadboard. In the lab you build the reader and the writer that all later protocols stand on.
