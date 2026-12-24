# One value for the state

**Where we are.** Your `lifeline` from module 14 connects, waits, retries and switches LEDs. Its knowledge about "where are we?" is spread over a pointer, two timers and two `bool`s. It works, but each new feature has to check all of them. Now we give that knowledge one place.

## Too many switches

Imagine a device with these four variables:

```cpp
bool connecting, online, waiting_for_retry, stopping;
```

Four switches can be set in 2 × 2 × 2 × 2 = 16 ways. How many make sense? Connecting, online, waiting, stopping, and none of them: five. The other eleven, such as "online and waiting for a retry", should never happen. Nothing in the program forbids them. One day a message arrives in an unusual order, one `= false` is missing, and the device shows green while it is offline.

A traffic light does it better. It has one position, and from red it can only go to one place. Nobody asks "is red off and green on?"

> **Key term — state machine:** a fixed list of states, of which exactly one is current, and a table that says which event leads from which state to which other state.

You have seen a small one: `HubState` in module 09 said which messages were allowed. Here the state steers the whole device.

## States, events, effects

Three words are worth keeping apart:

| Word | Question | Examples |
|---|---|---|
| state | what are we doing right now? | `Idle`, `Holding` |
| event | what has happened? | the button was pressed, a timer ran out |
| effect | what do we do about it? | switch an LED, start a timer |

Our example is a **factory reset**. Many devices have it: hold the button for three seconds and let go, and the settings are deleted. A short press by accident must do nothing. So the device should also *show* when the three seconds are over.

```text
          Press              HoldTimer (3 s)
  +------+ ----> +---------+ ----> +-------+
  | Idle |       | Holding |       | Armed |
  +------+ <---- +---------+       +---+---+
          Release   yellow            | red
                                      | Release
                                      v
                                   +------+
                                   | Done | green
                                   +------+
```

As a table, with "–" for "nothing changes":

| State | Press | Release | HoldTimer |
|---|---|---|---|
| Idle | Holding | – | – |
| Holding | – | Idle | Armed |
| Armed | – | Done | – |
| Done | – | – | – |

Four states times three events are twelve boxes. Filling in every box is the real work, and it is thinking, not typing. What if the timer fires after the button was released? The box Idle/HoldTimer answers it: nothing. You did not need to remember to stop the timer.

> **Common mistake:** Treating an event that does not fit as a bug, and ending the program. Late events are normal. A timer can fire in the same turn of the loop in which you stopped it. "Nothing changes" is the right answer.

## See it in C++

`demos/hold_to_reset.cpp`:

```cpp
// Hold the button for three seconds to ask for a factory reset. A short press must do nothing.
// The program is one value, State, and one table of allowed changes.
//   hold_to_reset          Ctrl-C ends it. With NK_SIM=1, Enter presses, Enter again lets go.
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <iostream>
#include <thread>

#include "nk/bench.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

enum class State { Idle, Holding, Armed, Done };
enum class Event { Press, Release, HoldTimer };

// Changes nothing and touches no hardware. An event that means nothing here leaves the state alone.
State next(State state, Event event) {
  switch (state) {
    case State::Idle:
      if (event == Event::Press) return State::Holding;
      break;
    case State::Holding:
      if (event == Event::Release) return State::Idle;
      if (event == Event::HoldTimer) return State::Armed;
      break;
    case State::Armed:
      if (event == Event::Release) return State::Done;
      break;
    case State::Done:
      break;   // final
  }
  return state;
}

const char* name(State state) {
  switch (state) {
    case State::Idle: return "Idle";
    case State::Holding: return "Holding";
    case State::Armed: return "Armed";
    case State::Done: return "Done";
  }
  return "?";
}

int main() {
  try {
    nk::Bench bench = nk::open_bench();
    State state = State::Idle;
    Clock::time_point deadline{};   // only meaningful in Holding

    // The one place where the state changes, and where entering a state has its effects.
    const auto handle = [&](Event event) {
      const State before = state;
      state = next(state, event);
      if (state == before) return;
      std::cout << name(before) << " -> " << name(state) << std::endl;
      if (state == State::Holding) deadline = Clock::now() + 3s;
      bench.yellow->set(state == State::Holding);
      bench.red->set(state == State::Armed);
      bench.green->set(state == State::Done);
    };

    bool held = false;   // simulation only
    while (state != State::Done) {
      int wait_ms = -1;
      if (state == State::Holding) {
        const auto left = std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now());
        wait_ms = static_cast<int>(std::max<std::chrono::milliseconds::rep>(left.count(), 0));
      }
      pollfd sources[] = {{bench.button->fd(), POLLIN, 0}, {bench.simulated ? 0 : -1, POLLIN, 0}};
      if (::poll(sources, 2, wait_ms) == 0) handle(Event::HoldTimer);
      if (sources[1].revents != 0) {   // Enter: change between pressed and released
        char text[64];
        if (::read(0, text, sizeof text) <= 0) return 0;
        auto& fake = static_cast<nk::FakeInput&>(*bench.button);
        held = !held;
        held ? fake.press() : fake.release();
      }
      while (const auto edge = bench.button->read_event()) {
        handle(edge->pressed ? Event::Press : Event::Release);
      }
    }
    std::cout << "a real device would now delete its settings and restart" << std::endl;
    std::this_thread::sleep_for(2s);
  } catch (const std::exception& problem) {
    std::cerr << "hold_to_reset: " << problem.what() << "\n";
    return 1;
  }
}
```

Look at the division of labour.

- **`next` only decides.** It gets a state and an event and returns a state. It switches no LED and asks no clock. So a test can try all twelve boxes in a microsecond, without a breadboard.
- **`handle` is the only place that assigns `state`.** If the state is ever wrong, there is one line to look at. It also prints every change. That line is the most useful log a device can have.
- **Effects belong to entering a state.** The timer starts when we *enter* `Holding`. The LEDs are calculated from the state, all three every time. No path through the program can forget one.
- **The switch has no `default`.** `-Wall` warns when a `switch` over an `enum class` misses a value. Add a state next year, and the compiler shows you every place that must learn about it. A `default` would silence that warning.
- `poll` gets the time that is left as its timeout, so it returns 0 when the three seconds are over. A `pollfd` with descriptor -1 is ignored by the kernel, which is how the keyboard is left out on the real board. In a larger program, `TimerFd` in the event loop does this job.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m20/hold_to_reset
```

> **On the bench:** Press the button briefly: yellow flashes, nothing else. Now hold it until red comes on, and let go. Green lights up for two seconds.

The text that belongs to this looks the same on the Pi and in the simulation (`NK_SIM=1`, where Enter presses the button and Enter again lets go):

```text
Idle -> Holding
Holding -> Idle
Idle -> Holding
Holding -> Armed
Armed -> Done
a real device would now delete its settings and restart
```

The first two lines are the short press.

## The states of our device

For the network part of a device, six states are enough. You will write this machine in the lab:

| State | Meaning | Left by |
|---|---|---|
| `Booting` | reading the settings, opening the parts | `BootOk`, `BootFailed` |
| `Connecting` | trying to reach the broker | `Connected`, `ConnectFailed` |
| `Online` | the broker answers | `ConnectionLost` |
| `Backoff` | waiting before the next attempt | `RetryTimer` |
| `Fault` | something is wrong that waiting cannot repair | a person |
| `Stopping` | tidying up | nothing |

The difference between `Backoff` and `Fault` matters. A broker that does not answer may answer in a minute, so we try again for ever. A settings file with a mistake will have the same mistake in a minute. Trying again would only hide the problem behind busy LEDs. The device shows red and waits for somebody to repair it.

> **Pi 4B limit:** The device has no screen, and with no network it cannot tell you anything. Three LEDs are all it has to say what is wrong, and three LEDs have eight patterns. Six states fit. Fix the patterns once, and write them on the sticker.

## Check yourself

1. The table for `hold_to_reset` says that Press in `Holding` changes nothing. The button is already down. How can another Press arrive at all?

<details><summary>Answer</summary>Contact bounce that got through the debouncing, or a Release event that was lost because the event store was full (module 03). Hardware does surprising things, and the table has an answer for each of them.</details>

2. Where would you add "blink yellow quickly during the last second"?

<details><summary>Answer</summary>Either as a new state between Holding and Armed, with its own LED effect, or as an effect inside Holding. If other events should behave differently in that second, it is a state. If it is decoration only, it is an effect.</details>

3. Why does a device with a wrong password for the broker belong in `Backoff` and not in `Fault`?

<details><summary>Answer</summary>The mistake may be at the other end: somebody is setting up the broker at this moment. Trying again with growing pauses costs nothing and repairs itself. <code>Fault</code> is for problems that only a person at the device can repair.</details>

## Recap

- One `enum class` value replaces a handful of `bool`s, and impossible combinations cannot be written down.
- Decide in a pure function, act in one `handle` function, and calculate the LEDs from the state.
- An event that does not fit leaves the state unchanged. No `default` in the switch, so that the compiler helps.

The state lives in memory, and it is right to lose it at a restart. Readings and settings must not be lost. So now we look at what "saved" really means.
