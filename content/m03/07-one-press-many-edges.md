# One press, many edges: bounce

**Where we are.** Since lesson 6 the kernel notes every change of the button's wire, with its time. That is more honest than you want. A button is a piece of mechanics, and one press of your finger is not one change on the wire.

## A ball on the floor

Drop a ball. It doesn't land once. It hits the floor, jumps up, and hits it again, each time a little less, until it lies still.

The two pieces of metal in a button do the same. When they meet, they spring apart and meet again, for a few thousandths of a second. When you let go, it can happen once more.

> **Key term — contact bounce:** the rapid opening and closing of a contact each time it is switched.

```text
 what your finger does
 released ------+
                |
 pressed        +-------------------------------

 what the wire does
 released ------+  +-+ +-+
                |  | | | |
 pressed        +--+ +-+ +----------------------
                |<------>|
                 up to a few milliseconds
```

Your finger pressed once. The kernel reports five edges, and three of them say "pressed". A program that switches an LED over at each press switches three times here. Three is odd, so the LED ends up right, by luck. If the metal jumps once less next time, the program switches twice, and it looks as if nobody had pressed.

## Wait until it is quiet

You know the cure from the ball: don't count the jumps, wait until it lies still.

> **Key term — debouncing:** reporting a change only after the level has stayed the same for a certain time.

The rule has two parts. Every change on the wire starts the waiting time **again**. When the wire has been quiet for the whole time, the level is compared with the one that was reported last. If it is different, there is one event.

So how long should the waiting time be? You can try that without a button.

## See it in C++

`demos/bounce.cpp` is a model. The changes on the wire are invented, and the rule is the one from above:

```cpp
// A model of a bouncing button. No hardware: the contact's changes are invented, the rule is real.
//   bounce MILLISECONDS   debounce with this time; 0 reports every change
#include <charconv>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <optional>
#include <string_view>
#include <vector>

using namespace std::chrono_literals;
using std::chrono::microseconds;

struct Change {
  microseconds at;
  bool closed;  // true: the two pieces of metal touch
};

double in_ms(microseconds t) { return static_cast<double>(t.count()) / 1000.0; }

// The rule: every change starts the waiting time again. Only when the contact has been quiet for
// the whole time is its level looked at, and reported if it is not the one we reported last.
// The list is complete, so we may look at the next change. After the last one it stays quiet.
std::vector<Change> debounce(const std::vector<Change>& raw, microseconds quiet) {
  std::vector<Change> reported;
  bool last = false;  // the button starts open
  for (std::size_t i = 0; i < raw.size(); ++i) {
    const bool disturbed = i + 1 < raw.size() && raw[i + 1].at - raw[i].at < quiet;
    if (disturbed || raw[i].closed == last) continue;
    last = raw[i].closed;
    reported.push_back({raw[i].at + quiet, last});
  }
  return reported;
}

// The whole text must be a number of milliseconds, at most one minute. Otherwise: nothing.
std::optional<std::uint32_t> parse_ms(std::string_view text) {
  std::uint32_t value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end || value > 60'000) return std::nullopt;
  return value;
}

int main(int argc, char** argv) {
  const std::optional<std::uint32_t> ms = argc == 2 ? parse_ms(argv[1]) : std::nullopt;
  if (!ms) {
    std::cerr << "usage: bounce MILLISECONDS   from 0 to 60000\n";
    return 2;
  }
  // One press of 90 ms by a finger. The contact bounces when it closes and when it opens.
  const std::vector<Change> raw{{0us, true},       {300us, false},    {500us, true},
                                {1900us, false},   {3200us, true},    {90'000us, false},
                                {90'200us, true},  {91'000us, false}};
  const std::vector<Change> reported = debounce(raw, std::chrono::milliseconds(*ms));
  std::cout << raw.size() << " changes on the wire, " << reported.size() << " reported\n"
            << std::fixed << std::setprecision(1);
  for (const Change& change : reported) {
    std::cout << std::setw(8) << in_ms(change.at) << " ms  "
              << (change.closed ? "pressed" : "released") << "\n";
  }
  return 0;
}
```

- `raw` is one press of about 90 ms. The contact bounces for 3.2 ms when it closes, and for 1 ms when it opens. `300us` is 300 microseconds.
- `disturbed` is the first part of the rule: the next change came before the time was up.
- `raw[i].closed == last` is the second part: it is quiet, but nothing new.
- An event is reported at the **end** of the quiet time, and the model gives it that time. So it is late by the waiting time.
- `parse_ms` is the one from lesson 6.

**One thing in the model a real program cannot do.** `raw[i + 1]` is a look into the future. The model may look, because the whole list is there before it starts. After the last change it takes for granted that nothing more follows. When a real button changes, nobody knows yet whether another change will come. So a live program, or the kernel, does it with a timer:

1. At **every** change, set the timer to the full waiting time. If it was running, it starts again from the beginning.
2. When the timer runs out, it has been quiet for long enough. Only now look at the level, and report it if it is new.

The result is the same. The timer waits for what the model looks up.

## Run it

Four waiting times, one press:

```text
pi@sentinel:~/course/code $ ./build/m03/bounce 0
8 changes on the wire, 8 reported
     0.0 ms  pressed
     0.3 ms  released
     0.5 ms  pressed
     1.9 ms  released
     3.2 ms  pressed
    90.0 ms  released
    90.2 ms  pressed
    91.0 ms  released
pi@sentinel:~/course/code $ ./build/m03/bounce 1
8 changes on the wire, 4 reported
     1.5 ms  pressed
     2.9 ms  released
     4.2 ms  pressed
    92.0 ms  released
pi@sentinel:~/course/code $ ./build/m03/bounce 5
8 changes on the wire, 2 reported
     8.2 ms  pressed
    96.0 ms  released
pi@sentinel:~/course/code $ ./build/m03/bounce 100
8 changes on the wire, 0 reported
```

| Waiting time | Result |
|---|---|
| 0 ms | every jump of the metal is an event |
| 1 ms | too short: one jump lasted longer, and one press counts as two |
| **5 ms** | one press, one release |
| 100 ms | too long: the finger was gone again before the time was up |

The last row surprises most people. The press doesn't come late, it doesn't come **at all**. After 100 quiet milliseconds the button is open, as it was before, so there is nothing to report. **Remember:** a press that is shorter than the debounce time is lost.

Look at the times in the model for 5 ms. The metal touched at 0.0, and the report says 8.2: the last jump at 3.2, plus 5. The release at 91.0 is reported at 96.0. Both are late by the same 5 ms, counted from the last jump. So the time between them, 87.8 ms, is still a good measure for how long the finger was down.

```visual
file: quiet-time.html
caption: Choose a waiting time and watch which bars get full. Only a full bar can report something.
text: On the left are the eight changes on the wire, one row each: closed at 0.0 ms, open at 0.3, closed at 0.5, open at 1.9, closed at 3.2, open at 90.0, closed at 90.2 and open at 91.0. On the right each change has a bar for the waiting time. It starts empty at every change. If the next change comes before it is full, it stops, and the waiting time starts again in the next row. If it gets full, the level is looked at, and reported if it is new. You choose 1, 5 or 100 ms, and each of the eight steps is one change.
  With 5 ms, the bars of changes 1 to 4 stop after 0.3, 0.2, 1.4 and 1.3 ms. The bar of change 5 gets full: “pressed” is reported at 8.2 ms. The bars of changes 6 and 7 stop after 0.2 and 0.8 ms. The bar of change 8 gets full: “released” is reported at 96.0 ms. One press, one release.
  With 1 ms, the bars of changes 3 and 4 get full as well. Reported are pressed at 1.5 ms, released at 2.9, pressed at 4.2 and released at 92.0. One press counts as two.
  With 100 ms, only the bar of change 8 gets full. But then the button is open, as it was before the press, so there is nothing new. Nothing is reported, and the press is lost.
```

## Let the kernel do it

You don't have to write this rule for your button. The kernel has it built in. The debounce time is a number, so it does not fit into a flag. It goes into `attrs`, a list of extra settings inside the config. This is the block from lesson 6:

```cpp
    request.config.num_attrs = 1;       // one extra setting...
    request.config.attrs[0].mask = 1;   // ...for the first line of the request
    request.config.attrs[0].attr.id = GPIO_V2_LINE_ATTR_ID_DEBOUNCE;
    request.config.attrs[0].attr.debounce_period_us = debounce_ms * 1000;
```

- `num_attrs = 1` says how many entries of the list are used. If you forget it, the kernel doesn't look at the list, and doesn't complain either.
- `mask = 1` says that the entry is for the first line of the request, as in lesson 4.
- `attr.id` says which setting it is, and `attr.debounce_period_us` holds the value. The unit is **microseconds**.

We use 5 ms: longer than most buttons bounce, and far too short for a finger. Take the 5 ms as "about 5" and not as exact.

Which moment does the kernel write into a debounced event, the change on the wire or the end of the quiet time? In our model it is the end. For the real kernel we leave the question open, because we have not measured it on our board. Don't build anything on it. How long a press lasted doesn't depend on it: both events of a press are treated alike.

> **Pi 4B limit:** Why let the kernel do it, and not your program? Your program may be asleep while the contact bounces. The kernel notices each change at once, so its debouncing is better than anything you could do afterwards.

> **Common mistake:** Curing bounce with a `sleep` after each press. The edges of the bounce are still in the queue. When the program wakes up, it finds them there and counts them.

> **On the bench:** Run `./build/m03/button_events 0`, without debouncing, and press a few times. Look for extra lines with gaps far below a millisecond or of a few. Some buttons bounce at each press, some only now and then, and mostly when you press slowly or let go. Ten presses without a bounce don't prove that your button has none.

## Check yourself

1. You set the debounce time to 200 ms "to be on the safe side". A visitor taps the button for 80 ms. What does your program get?

<details><summary>Answer</summary>Nothing, neither a press nor a release. When the wire has been quiet for 200 ms, the button is open, and that is what was reported last.</details>

2. You run the model with 20 ms in place of 5: `./build/m03/bounce 20`. What happens to the reported times, and what to the length of the press?

<details><summary>Answer</summary>Each report comes 15 ms later: 23.2 and 111.0 ms, in place of 8.2 and 96.0. The length stays at 87.8 ms, because the press and the release move by the same amount.</details>

3. A program sets `attrs[0]` correctly and forgets `num_attrs`. How do you notice?

<details><summary>Answer</summary>Not at the request, which succeeds. You notice when one press now and then counts twice. The debounce time was never used.</details>

## Recap

- One press makes a burst of edges, because metal bounces.
- Debouncing waits until the wire is quiet. Too short a time lets jumps through, and too long a time swallows real presses.
- The kernel does it for you: one entry in `attrs`, in microseconds, and `num_attrs = 1`.

You can now test a button by pressing it. But who presses it 500 times, in the middle of the night, to check your latest change? For that, a program must be able to work with a button that isn't there.
