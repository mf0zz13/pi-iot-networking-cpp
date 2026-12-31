# Clear the table once

**Where we are.** The rules of your decoder are complete (lessons 9 and 10). In lesson 2, `next` took each record off the table with `erase`, right after it had been read. That is correct. But when a lot is waiting, most of the time goes into tidying up. In this lesson you measure that, and get to know the small trick that the decoders of this course use.

## Moving up, again and again

Sixty people are standing in a queue, close together. Whenever the first one leaves, all the others take a step forward. It would be less work if they stayed where they are, and only the *counter* moved along the queue. At the end everybody moves up once.

A `std::vector` and a `std::string` have no gap at the front. If you erase the first 31 bytes, everything behind them moves forward by 31 places:

```text
 erase after each frame
 [ 1 | 2 | 3 | 4 | ha ]
 [ 2 | 3 | 4 | ha ]          everything has moved
 [ 3 | 4 | ha ]              and again
 [ 4 | ha ]                  and again
 [ ha ]                      and again

 remember how far you are
 [ 1 | 2 | 3 | 4 | ha ]
                  ^ consumed_       nothing has moved
 [ ha ]                      once, at the next feed
```

> **Key term — consumed_:** the number of bytes at the front of the buffer that have been handed out already. They are still lying there, but nobody looks at them any more.

So the work is shared out like this:

| Function | Does |
|---|---|
| `next()` | reads from `consumed_` on, and moves `consumed_` forward after each complete frame. Erases nothing |
| `feed()` | erases the first `consumed_` bytes, sets `consumed_` back to 0, and only then appends the new piece |

Why in `feed`, of all places? There the table is touched in any case. And between two receives there may be sixty frames, but there is only one `feed`.

## See it in C++

`demos/clear_once.cpp` lays frames of 31 bytes on the table, and takes them off in both ways:

```cpp
// Many small frames lie on the table. Who clears it, and how often?
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>

#include "nk/bytes.hpp"

constexpr std::size_t frame_size = 31;   // one telemetry frame

// Takes every frame off the table at once: all that lies behind it moves up.
std::uint64_t clear_every_time(nk::Bytes table) {
  std::uint64_t moved = 0;
  while (table.size() >= frame_size) {
    table.erase(table.begin(), table.begin() + frame_size);
    moved += table.size();
  }
  return moved;
}

// Only remembers how far it has come, and clears the table once at the end.
std::uint64_t clear_once(nk::Bytes table) {
  std::size_t consumed = 0;
  while (table.size() - consumed >= frame_size) consumed += frame_size;
  table.erase(table.begin(), table.begin() + static_cast<std::ptrdiff_t>(consumed));
  return table.size();
}

void measure(const char* name, std::uint64_t (*work)(nk::Bytes), std::size_t frames) {
  using Clock = std::chrono::steady_clock;
  const nk::Bytes table(frames * frame_size + 5);   // and 5 bytes of a frame that is not finished
  const auto start = Clock::now();
  const std::uint64_t moved = work(table);
  const std::chrono::duration<double, std::milli> time = Clock::now() - start;
  std::cout << "  " << name << std::setw(12) << moved << " bytes moved, " << std::fixed
            << std::setprecision(1) << std::setw(7) << time.count() << " ms\n";
}

int main() {
  for (const std::size_t frames : {60, 1000, 4000, 16000}) {
    std::cout << frames << " frames\n";
    measure("clear every time", clear_every_time, frames);
    measure("clear once      ", clear_once, frames);
  }
}
```

- Both functions get the table **by value**, so each works on a copy of its own (module 02).
- `clear_every_time` counts how many bytes `erase` has to move.
- In `clear_once`, a finished frame is one addition. At the end there is a single `erase`. In your decoder the two halves are in two functions: the `while` stands for the calls of `next()`, `consumed` for the member `consumed_`, and the `erase` for the next `feed()`.
- `static_cast<std::ptrdiff_t>(consumed)` turns the number into one with a sign. An iterator can be moved forward and back, so it is moved by a `std::ptrdiff_t`, which may be negative. `consumed` is a `std::size_t`, which can't be. The cast says that this conversion is meant.
- `work` in `measure` is a pointer to a function, like `judge` in lesson 9.
- The 5 additional bytes are the beginning of a frame that hasn't arrived yet. They have to survive in both cases.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m09/clear_once
60 frames
  clear every time       55170 bytes moved,     0.1 ms
  clear once                 5 bytes moved,     0.0 ms
1000 frames
  clear every time    15489500 bytes moved,     2.2 ms
  clear once                 5 bytes moved,     0.0 ms
4000 frames
  clear every time   247958000 bytes moved,    29.8 ms
  clear once                 5 bytes moved,     0.3 ms
16000 frames
  clear every time  3967832000 bytes moved,   631.6 ms
  clear once                 5 bytes moved,     0.8 ms
```

Look at the first column of numbers. Four times as many frames cost **sixteen** times as much moving. With 16,000 frames, nearly 4 GB are moved in order to read half a megabyte.

And be honest about the first block: with 60 frames neither of them costs anything that you could feel. A receive of 2048 bytes brings about 66 frames, so in the lab you wouldn't notice the difference. It shows when a lot is waiting at once: after a pause, with a large receive buffer, or when you read a recording from a file.

Then why do it at all? It is hardly more work, and it can't surprise you later. A program whose time grows with the square of the load is quick in every test, and slow on the day that matters.

## Two mistakes that this trick invites

The trick has a price: there are now two things that have to fit together, the buffer and the number.

**`consumed_` isn't set back to 0.** The front has been erased, and the number still says "begin at 31". So `next` begins in the middle of a frame, or behind the end of the buffer. The first frames work, because it takes a second `feed` to go wrong.

**`feed` only appends.** Both lines are missing, the `erase` and the `consumed_ = 0`. Everything works! Every frame comes out right, and in every test. But the buffer keeps everything that has ever arrived. A node that receives one frame a second has gathered 2.7 MB after a day, and a gigabyte after a year. Then it ends, for no reason that anybody can see. The tests of the lab look for this one, too.

(If only the `erase` is missing, you notice at once. `consumed_ = 0` then sends `next` back to the old frames, and it hands them out a second time.)

> **Common mistake:** Returning a *view* of the payload from `next()`, to save the copy. A `ByteView` points into the buffer, and the next `feed` moves everything there. Whoever still holds the view then reads somebody else's bytes. That is why `next()` hands out a payload that owns its bytes.

> **Pi 4B limit:** The 4 GB in the last block took more than half a second. During that time the program hears no command and reads no sensor. On a small computer it pays to ask how the work grows with the load.

> **On the bench:** Change the numbers in the last loop to `32000`, and predict both times first. Then build and run it. Which of the two did you guess better?

## Check yourself

1. The buffer holds three finished frames of 31 bytes and 10 bytes of a fourth. `next()` has been called until nullopt. How large is the buffer now, and what is `consumed_`?

<details><summary>Answer</summary>The buffer still has 103 bytes, and <code>consumed_</code> is 93. After the next <code>feed</code>, <code>consumed_</code> is 0, and at the front lie the 10 bytes, with the new piece behind them.</details>

2. Does `feed` have to erase *before* it appends?

<details><summary>Answer</summary>Strictly speaking, no: the finished bytes are at the front in either case. But then the buffer is larger for a moment than necessary, and the old bytes may be copied once more when it grows. Tidy up first, then lay down the new things.</details>

3. A colleague doesn't erase in `feed` either, but calls `buffer_.clear()` as soon as `next()` returns nullopt. What gets lost?

<details><summary>Answer</summary>The beginning of the next frame. nullopt means "not yet", and what lies there is the first half. Every frame that is cut in two would disappear.</details>

## Recap

- Erasing at the front moves everything behind it. For each frame anew, that grows with the square of the load.
- `next()` moves `consumed_` forward. `feed()` clears up once, sets it back to 0, and appends.
- Hand out copies. A view of a buffer lives only until the next `feed`.

The decoder is finished. Two programs can exchange messages now, whatever the network does with the bytes. And still they can talk past each other.
