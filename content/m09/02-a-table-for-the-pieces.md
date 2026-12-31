# A table for the pieces

**Where we are.** In lesson 1 a device lost its commands, because it took each piece for a message. Now you build the part that was missing. It takes pieces of any size, and gives back whole messages. You will meet its shape in every module from here on.

## What read_line did, and what it cost

`read_line` from module 08 was correct. It read one byte with each `recv_some`, up to the newline. So it never took too much from the kernel, and never had to keep anything for later.

The price is one system call for each byte. `led red on` with its newline costs 11 of them. For a command now and then nobody notices. A device that sends and receives all day pays for it all day.

It is better to take everything that is there with one call, and to sort it afterwards. But then you sometimes hold half a message in your hand. Where do you put it?

## The sorting table

Put a table under the slot where the paper tape comes out. You tear off whatever is there and lay it on the table, joined to what is lying there already. Then you ask: "Is there a complete message on the table?" If so, you take it away and ask again. If not, you wait for more tape.

The table is the important part. Half a message **stays** on it until the other half has come. A receiver without a table has no place for the half, and loses it.

> **Key term — streaming decoder:** an object that takes a stream in pieces of any size, keeps what is unfinished, and hands out complete messages one by one.

Every streaming decoder in this course has the same two functions:

| Function | What it does | What it never does |
|---|---|---|
| `feed(piece)` | puts the piece on the table | judge it |
| `next()` | hands out one complete message, or `std::nullopt` for "I need more" | wait, or touch a socket |

And there is one rule for the caller: after each `feed`, call `next` **until it returns nullopt**.

```text
      +--> recv_some ---> 0 bytes? ---> the end
      |        |
      |     feed(piece)
      |        |
      |     next() ----> a message: use it --+
      |      |  ^                            |
      |      |  +----------------------------+
      |   nullopt
      +------+
```

The inner loop is there for glued messages, and the outer one for cut ones. You need both.

## See it in C++

`demos/record_decoder.cpp` reads records that end with `;`. There is no network in it, and that is an advantage of this shape: you can feed a decoder by hand, with exactly the pieces that worry you.

```cpp
// A streaming decoder: pieces of any size go in, whole records come out.
// Every record ends with ';'.
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

class RecordDecoder {
 public:
  // Take whatever the network has brought. Judge nothing.
  void feed(std::string_view piece) { table_ += piece; }

  // One complete record, or nullopt: "I need more".
  std::optional<std::string> next() {
    const std::size_t end = table_.find(';');
    if (end == std::string::npos) return std::nullopt;   // and everything stays on the table
    const std::string record = table_.substr(0, end);
    table_.erase(0, end + 1);   // the record and its ';'
    return record;
  }

 private:
  std::string table_;   // what has arrived and was not handed out yet
};

int main() {
  RecordDecoder decoder;
  for (const char* piece : {"re", "d on;gree", "n off;;yellow on;bl", "ink;"}) {
    std::cout << "feed [" << piece << "]\n";
    decoder.feed(piece);
    while (const auto record = decoder.next()) {
      std::cout << "    record [" << *record << "]\n";
    }
    std::cout << "    needs more\n";
  }
}
```

- `feed` is one line. It has no opinion about the bytes, so nothing that a sender writes can make it fail. It does need memory for them, and that can run out. Lessons 4 and 8 are about that.
- `find(';')` returns the position of the first `;`, or `std::string::npos` for "there is none".
- If there is none, `next` returns and has changed **nothing**. That is what "stays on the table" means in code.
- `substr` copies the record. Then `erase` removes the record **and** its end mark.
- In `main` you see the inner loop of the picture, `while (const auto record = decoder.next())`. A `std::optional` counts as true if there is something in it.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/record_decoder
feed [re]
    needs more
feed [d on;gree]
    record [red on]
    needs more
feed [n off;;yellow on;bl]
    record [green off]
    record []
    record [yellow on]
    needs more
feed [ink;]
    record [blink]
    needs more
```

- The first piece, `re`, gives nothing. It isn't lost either: with the second piece it becomes `red on`.
- The third piece completes one record and brings two more. The inner loop took all three of them off the table.
- One of them is empty, `[]`. An empty record is a message with nothing in it. Whether that makes sense is a question for the program, and not for the decoder.
- `bl` waits on the table until `ink;` arrives.

```visual
file: while-or-if.html
caption: Four pieces, five records. Choose how often the program asks after each piece, and look at what is left on the table.
text: At the top are the four pieces of the demo, in the middle is the table inside the decoder, and at the bottom are five places for the records that have been handed out. On the table a complete record has a solid border, and what is unfinished has a dashed one. You choose whether the program asks next() with "while" or with "if".
  While, step 1: the piece "re" comes. No end mark is in it, so next() says "I need more", and the piece stays on the table.
  Steps 2 and 3: "d on;gree" joins it. Now "red on;" is complete and is handed out. "gree" stays.
  Steps 4 to 7: "n off;;yellow on;bl" completes three records at once. next() hands out "green off", then the empty record, then "yellow on". "bl" stays.
  Steps 8 and 9: "ink;" comes, and "blink" is handed out. All five records are out, and the table is empty.
  If, steps 1 to 3: the same pieces come, and the same record is handed out. The difference is in the last question: "while" has asked once more and heard "I need more", and "if" has not asked again.
  Steps 4 and 5: three records are complete, but the program asks only once and gets "green off". The other two stay on the table.
  Steps 6 and 7: "ink;" comes, the program asks once more, and gets the empty record. "yellow on" and "blink" are complete, and nobody takes them.
  The picture is a simulation of the demo, and of the same demo with "if".
```

> **Common mistake:** Writing `if (auto record = decoder.next())` in place of `while`. With one record for each piece there is no difference. If two arrive together, the second one stays on the table, complete, until the next piece comes. With the four pieces of the demo, `yellow on` and `blink` would still be lying there at the end. For a device that waits for commands, the next piece can be minutes away, or never come. The LED "sometimes hangs", and nobody finds out why.

> **Common mistake:** Forgetting the `+ 1` in `erase`. Then the `;` stays on the table. It ends an empty record, which is taken off, and the same `;` is still there. The inner loop never ends.

> **Pi 4B limit:** Each system call is a trip into the kernel and back. With one call for everything that has arrived, a message gets *cheaper* when the Pi is busy: the longer your program was away, the more it takes with the next call.

> **On the bench:** Change the pieces in `main`, and predict the output first. Try all five records in one piece, the empty one too. Then try one letter for each piece. The records must be the same each time. That is the test for every decoder, and the tests of the lab do exactly this to yours.

## Check yourself

1. A decoder for `;` gets the pieces `a;b`, `;`, `;c`. What does it hand out after each one?

<details><summary>Answer</summary>After the first: <code>a</code>. After the second: <code>b</code>. After the third: an empty record, and <code>c</code> stays on the table.</details>

2. Why does the decoder not call `recv_some` itself, when it needs more?

<details><summary>Answer</summary>Then it would wait, and the whole program with it. This way the caller decides when there is time for the network. And the decoder can be tested without any network.</details>

3. A colleague calls `next` until it returns nullopt, but only after the *whole* stream has arrived and the client has hung up. What is wrong with that?

<details><summary>Answer</summary>Nothing about the records. But the client waits for an answer to its first command and doesn't hang up, and the server waits for the hang-up. Both wait for ever.</details>

## Recap

- A streaming decoder is a table with two functions. `feed` puts bytes on it, and `next` takes complete messages off.
- `nullopt` means "I need more", and until then nothing changes.
- Call `next` until it returns nullopt, after every single `feed`.

The `;` was our own invention. The end mark that the whole world uses is the newline, and unfortunately the world doesn't agree on what that is.
