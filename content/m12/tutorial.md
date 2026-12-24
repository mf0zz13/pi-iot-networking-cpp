# Tutorial: the bench crew

You are going to build `bench_crew`: four threads that share one breadboard. One reads the sensor, one shows the temperature on the LEDs, one tells it to visitors over the network, and the main thread waits for the button. Each does its job without waiting for the others. A silent visitor can no longer freeze your LEDs.

You need the breadboard from modules 03 and 05, two SSH windows and about 40 minutes. The user `pi` may use the pins and the sensor through the groups `gpio` and `i2c`; nothing needs `sudo`.

**No breadboard at hand?** Put `NK_SIM=1` in front of the command. LED changes then appear as text, such as `[green] ON`. The outputs below were recorded that way. On the Pi your temperatures differ, and you see LEDs instead of lines.

## The plan: who owns what

The best way to avoid races is to share little. So before writing any code, we hand things out:

| Thing | Used only by |
|---|---|
| sensor | sensor thread |
| three LEDs | LED thread |
| listener and client connection | network thread |
| button | main thread |
| the latest temperature | **everybody: needs a mutex** |

```text
sensor thread -post()-> +-------+ -wait_newer()-> LED
                        | Board |                 thread
main thread ---stop()-> | mutex | -latest()-----> network
                        +-------+                 thread
```

One object is shared, the `Board`. Think of a noticeboard: the sensor thread pins up the newest value, and the others look at it. A noticeboard is not a queue. Nobody needs to see every value, only the latest.

## Step 1: The noticeboard and the sensor thread

**Goal:** one thread measures once a second, while `main` reads the board at its own pace.

Create the file `~/bench/bench_crew.cpp`:

```cpp
#include <chrono>
#include <condition_variable>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <optional>
#include <sstream>
#include <string>
#include <thread>

#include "nk/bench.hpp"

using namespace std::chrono_literals;

// The noticeboard in the middle: the latest temperature, and whether it is time to go home.
// It is the only object that several threads use.
class Board {
 public:
  void post(double celsius) {
    std::lock_guard lock(mutex_);
    celsius_ = celsius;
    ++version_;
    changed_.notify_all();
  }

  // The latest value, or nullopt before the first one.
  std::optional<double> latest() const {
    std::lock_guard lock(mutex_);
    return celsius_;
  }

  // Sleeps for `time`, but wakes up early when it is time to stop. Then it returns false.
  bool pause(std::chrono::milliseconds time) {
    std::unique_lock lock(mutex_);
    changed_.wait_for(lock, time, [this] { return stopping_; });
    return !stopping_;
  }

  void stop() {
    std::lock_guard lock(mutex_);
    stopping_ = true;
    changed_.notify_all();
  }

 private:
  mutable std::mutex mutex_;         // guards the three members below
  std::optional<double> celsius_;
  int version_ = 0;                  // how many values have been posted
  bool stopping_ = false;
  std::condition_variable changed_;  // "something above is different now"
};

// Only this thread uses the sensor.
void run_sensor(nk::Sensor& sensor, Board& board) {
  do {
    try {
      board.post(sensor.read().value);
    } catch (const std::exception& problem) {   // a loose wire must not end the program
      std::cerr << "sensor: " + std::string(problem.what()) + "\n";
    }
  } while (board.pause(1s));
}

std::string answer(const Board& board) {
  const std::optional<double> celsius = board.latest();
  if (!celsius) return "no reading yet\n";
  std::ostringstream text;
  text << std::fixed << std::setprecision(2) << *celsius << " C\n";
  return text.str();
}

// Stops the crew when it is destroyed, also if an exception ends main's work early.
struct StopAtEnd {
  Board& board;
  ~StopAtEnd() { board.stop(); }
};

int main() {
  nk::Bench bench = nk::open_bench();
  Board board;
  std::jthread sensor([&] { run_sensor(*bench.temperature, board); });
  const StopAtEnd stopper{board};   // declared last, so destroyed first: stop, then wait

  for (int i = 0; i < 4; ++i) {
    std::this_thread::sleep_for(700ms);
    std::cout << answer(board) << std::flush;
  }
}
```

**Run it:**

```text
pi@sentinel:~/bench $ g++ -std=c++20 -Wall -Wextra -Wpedantic -g \
    -I ~/course/code/netkit/include bench_crew.cpp -o bench_crew
pi@sentinel:~/bench $ ./bench_crew
21.00 C
21.21 C
21.42 C
21.42 C
```

**Why.**

- `main` looks every 700 ms, and the sensor thread measures every 1000 ms. So one value shows up twice. The two threads do not wait for each other.
- Every function of `Board` locks the same mutex. `mutex_` is `mutable`, because `latest()` is `const` and still has to lock.
- `pause` is a sleep that can be interrupted. `wait_for` works like `wait`, but gives up after a time. A plain `sleep_for(1s)` would make every shutdown wait for up to a second.
- `run_sensor` catches exceptions inside the thread. A loose sensor wire gives an error message, not the end of the program.
- `StopAtEnd` is RAII once more. It is declared after the thread, so it is destroyed first. It tells the sensor thread to stop, and then the `jthread` waits for it. In the other order, `main` would wait for ever for a thread that nobody told to stop.

## Step 2: The LED thread, asleep until something changes

**Goal:** green, yellow or red, depending on how far the temperature has risen since the start.

Add this function to `Board`, above `pause`:

```cpp
  // Sleeps until there is a value newer than number `seen`. nullopt = time to stop.
  std::optional<double> wait_newer(int& seen) {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [&] { return stopping_ || version_ != seen; });
    if (stopping_) return std::nullopt;
    seen = version_;
    return celsius_;
  }
```

Add this function above `answer`:

```cpp
// Only this thread uses the LEDs. It compares with the first reading, so that a room sensor
// and the much hotter CPU sensor both start at green.
void run_leds(nk::Bench& bench, Board& board) {
  int seen = 0;
  std::optional<double> first;
  while (const std::optional<double> now = board.wait_newer(seen)) {
    if (!first) first = now;
    const double rise = *now - *first;
    bench.green->set(rise < 0.5);
    bench.yellow->set(rise >= 0.5 && rise < 1.5);
    bench.red->set(rise >= 1.5);
  }
  bench.green->set(false);
  bench.yellow->set(false);
  bench.red->set(false);
}
```

In `main`, start the thread directly after `sensor`, and let the loop run 15 times instead of 4:

```cpp
  std::jthread leds([&] { run_leds(bench, board); });
```

**Run it** and put a finger on the TMP102. From the simulation:

```text
[green] ON
21.00 C
21.21 C
21.42 C
21.42 C
[green] off
[yellow] ON
21.62 C
…
22.49 C
[yellow] off
[red] ON
22.62 C
22.62 C
22.73 C
[red] off
```

**Why.** How does the LED thread know that a value is new? Comparing the temperatures would not do, since two readings can be equal. So the board counts: `version_` goes up with every `post`, and each reader remembers the last number it has `seen`. If the LED thread is late, it skips straight to the newest value. For an LED that is right. For a log it would be wrong, and you would use a queue. It is also the cure for the old readings of lesson 3's experiment: a noticeboard never hands out the past.

`wait_newer` has two reasons to wake up. It returns `nullopt` when the crew stops, and that ends the `while` loop. The LEDs are switched off by the same thread that switched them on. Nobody else touches them.

> **Pi 4B limit:** By default the TMP102 takes a new measurement four times a second, and I2C is a slow bus. Reading it more often gives you the same value again. That is one more reason to have one thread that reads and a board that everyone else can ask at any time.

## Step 3: The button sends everybody home

**Goal:** the program runs until you press the button, then ends in an orderly way.

Add `#include <poll.h>` as the first line. Put this function above `StopAtEnd`:

```cpp
// Returns when the button goes down, or when `seconds` are over (0 = no limit).
void wait_for_button(nk::InputPin& button, int seconds) {
  pollfd waiter{button.fd(), POLLIN, 0};
  while (::poll(&waiter, 1, seconds > 0 ? seconds * 1000 : -1) > 0) {
    const std::optional<nk::EdgeEvent> event = button.read_event();
    if (event && event->pressed) return;
  }
}
```

Replace `main`:

```cpp
int main(int argc, char** argv) {
  const int seconds = argc > 1 ? std::stoi(argv[1]) : 0;
  nk::Bench bench = nk::open_bench();
  Board board;
  std::jthread sensor([&] { run_sensor(*bench.temperature, board); });
  std::jthread leds([&] { run_leds(bench, board); });
  const StopAtEnd stopper{board};   // declared last, so destroyed first: stop, then wait
  std::cout << "crew at work\n" << std::flush;

  wait_for_button(*bench.button, seconds);
  std::cout << "going home\n" << std::flush;
}
```

**Run it:** `./bench_crew`, wait for yellow, press the button. In the simulation nobody can press it, so give the program five seconds instead, with `NK_SIM=1 ./bench_crew 5`:

```text
crew at work
[green] ON
[green] off
[yellow] ON
going home
[yellow] off
```

**Why.** The order at the end is the whole trick. `wait_for_button` returns. `main` reaches its closing brace, and the objects are destroyed from last to first:

1. `stopper` sets `stopping_` and notifies everybody.
2. `leds` is joined. Its thread wakes up, switches off the LEDs and ends.
3. `sensor` is joined. Its `pause` returns `false`.
4. `board` and `bench` go last, when no thread uses them any more.

The main thread does not calculate or display anything. It waits with `poll()` from module 03, and that costs nothing.

## Step 4: The network thread

**Goal:** a visitor connects with `nc`, presses Enter and gets the latest temperature.

Add four includes: `<array>`, `<cstdint>`, `"nk/tcp.hpp"` and `"nk/tcp_server.hpp"`. Add one function to `Board`, below `stop`:

```cpp
  bool stopping() const {
    std::lock_guard lock(mutex_);
    return stopping_;
  }
```

Add these two functions below `answer`:

```cpp
void serve_client(int fd, const Board& board) {
  nk::set_io_timeout(fd, 5s);
  nk::send_all(fd, nk::as_bytes("Press Enter for the latest temperature.\n"));
  std::array<std::uint8_t, 64> buffer;
  while (nk::recv_some(fd, buffer) > 0) nk::send_all(fd, nk::as_bytes(answer(board)));
}

// Only this thread uses the listener.
void run_network(int listener, const Board& board) {
  while (!board.stopping()) {
    pollfd waiter{listener, POLLIN, 0};
    if (::poll(&waiter, 1, 200) <= 0) continue;   // nobody came: look at the board again
    try {
      const nk::Accepted client = nk::tcp_accept(listener);
      std::cout << client.peer.to_string() + " connected\n" << std::flush;
      serve_client(client.fd.get(), board);
    } catch (const std::exception& problem) {
      std::cout << "client dropped: " + std::string(problem.what()) + "\n" << std::flush;
    }
  }
}
```

And the final `main`:

```cpp
int main(int argc, char** argv) {
  try {
    const auto port = static_cast<std::uint16_t>(argc > 1 ? std::stoi(argv[1]) : 5120);
    const std::string address = argc > 2 ? argv[2] : "127.0.0.1";
    const int seconds = argc > 3 ? std::stoi(argv[3]) : 0;

    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd listener = nk::tcp_listen(port, address);
    Board board;
    std::jthread sensor([&] { run_sensor(*bench.temperature, board); });
    std::jthread leds([&] { run_leds(bench, board); });
    std::jthread network([&] { run_network(listener.get(), board); });
    const StopAtEnd stopper{board};   // declared last, so destroyed first: stop, then wait
    std::cout << "crew at work on " + address + ":" + std::to_string(port) + "\n" << std::flush;

    wait_for_button(*bench.button, seconds);
    std::cout << "going home\n" << std::flush;
  } catch (const std::exception& problem) {
    std::cerr << "bench_crew: " << problem.what() << "\n";
    return 1;
  }
  std::cout << "all threads have finished\n";
}
```

**Run it** with `./bench_crew`, and visit from the second window. Press Enter twice, then Ctrl-C:

```text
$ nc 127.0.0.1 5120
Press Enter for the latest temperature.

21.21 C

21.42 C
```

**Why.** The network thread never touches the sensor. It asks the board, and the answer is there at once, even while a measurement is running. `answer` first gets a copy of the value. The mutex is free again before `send_all` starts. That was the rule in lesson 4: no lock while you wait for the network.

A thread that sleeps in `accept()` cannot hear the board's bell. So this one waits in `poll()` for at most 200 ms and then looks at `stopping()`. That is "asking every 200 ms", which lesson 3 called cheap but late. For shutting down, it is good enough. Module 13 finds a better way.

## Step 5: Attack it with silence

**Goal:** see what the threads have gained, and what they have not.

Start `./bench_crew`. In window 2, connect with `nc 127.0.0.1 5120` and type nothing. Watch the LEDs and warm the sensor. In window 3, connect as well and press Enter:

```text
crew at work on 127.0.0.1:5120
[green] ON
127.0.0.1:57646 connected
[green] off
[yellow] ON
client dropped: recv: Resource temporarily unavailable
127.0.0.1:57660 connected
[yellow] off
[red] ON
```

**What you should see.** The LEDs change colour while the silent visitor is connected. In module 08 the whole device would have stood still. But the second visitor waits: in our run 4.7 seconds, until the 5-second limit removes the first.

**Why.** We separated the jobs, but there is still only one clerk for visitors. The sensor and the LEDs are safe, and the visitors block each other as before. There is a second price. If you press the button while a silent visitor is connected, `main` waits until the timeout ends that conversation. The lab repairs the first problem, with a pool of workers.

To let your laptop visit, start `./bench_crew 5120 0.0.0.0` and use `nc PI-ADDRESS 5120` there.

> **Safety:** With `0.0.0.0` everyone on your network can read the temperature. Do that only at home, and stop the program afterwards.

## Step 6: Break it on purpose

**Goal:** prove that the mutex is needed, and that the tool finds it when it is missing.

Delete the line `std::lock_guard lock(mutex_);` in `latest()`. Build with TSan, start the program, and press Enter twice in `nc`:

```text
pi@sentinel:~/bench $ g++ -std=c++20 -g -fsanitize=thread \
    -I ~/course/code/netkit/include bench_crew.cpp -o bench_crew_tsan
pi@sentinel:~/bench $ ./bench_crew_tsan
…
WARNING: ThreadSanitizer: data race (pid=14372)
  Write of size 8 at 0x7ffe57d13cd8 by thread T1 (mutexes: write M0):
    #0 Board::post(double) bench_crew.cpp:27 …
    #1 run_sensor(nk::Sensor&, Board&) bench_crew.cpp:76 …
    …
  Previous read of size 8 at 0x7ffe57d13cd8 by thread T3:
    #0 Board::latest() const bench_crew.cpp:34 …
    #1 answer[abi:cxx11](Board const&) bench_crew.cpp:101 …
    …
SUMMARY: ThreadSanitizer: data race bench_crew.cpp:27 in Board::post(double)
```

Shortened at `…`; your line numbers may differ a little, and the read may come first and the write second. That depends on who was quicker. The report shows both sides. The writer holds a mutex: `(mutexes: write M0)`. The reader's line has no such note. That is how you recognise a forgotten lock at a glance.

**Why.** The temperatures printed by the broken program all looked right. Nothing but the tool could tell you. Put the line back, build again, repeat the visit: no report.

## What you built

A device with four jobs at once, one shared object, and an orderly end. The finished version is in `m12-threads/tutorial/bench_crew.cpp`.

You planned ownership first and locked only what was left. In the lab, the noticeboard becomes a queue: there, every item counts, and several workers wait for the next one.
