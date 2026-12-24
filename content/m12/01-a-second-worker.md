# One clerk is not enough: starting a second thread

**Where we are.** In module 08 you measured it: one silent client held `one_at_a_time` for seven seconds, and `knock` had to wait. The processor was idle all that time. The server waited in `recv()`, and nobody else was there to work. Module 11 had the same weakness in a smaller form: while `net_light` waits for a DNS answer it is deaf to its button, for up to three seconds. Every program so far can do only one thing at a time. This module hires more hands.

## More than one place in the code

Go back to the counter in module 08. One clerk serves one customer. If the customer searches a bag for a minute, the queue stands still. The clerk is not slow, only occupied. So the shop opens a second counter, with a second clerk. Both use the same shelves and the same till.

Your programs had one clerk. It started at the top of `main` and followed the code, one line after the other. That walk through the code is a **thread**. A program may have several.

> **Key term — thread:** one walk through the code of a process, with its own position and its own stack. All threads of a process share the same memory, the same objects and the same file descriptors.

```text
one process
+-------------------------------------------+
| shared: objects, heap, file descriptors   |
|                                           |
|  thread 1        thread 2      thread 3   |
|  in accept()     in recv()     in recv()  |
|  own stack       own stack     own stack  |
+-------------------------------------------+
```

The kernel decides which thread runs on which core, and for how long. It may stop a thread between any two steps and go on with another. If a thread waits in `recv()`, the kernel puts only that thread to sleep. The others run on. That is exactly what the server needs.

The Pi 4B has four cores, so four threads can really run at the same moment. If there are more, they take turns.

## std::jthread

In C++ a thread is an object. You give it a function:

```cpp
std::jthread helper(echo, std::move(client.fd));   // runs echo(...) in a new thread
```

| Rule | What it means for you |
|---|---|
| The thread starts in the constructor | There is no separate start call |
| Extra arguments are copied or moved into the thread | A `UniqueFd` must be moved, as everywhere. For a reference, use a lambda |
| The destructor waits until the function has returned | Leaving the scope can take time |
| It cannot be copied, only moved | It fits in a `std::vector`, with `emplace_back` |

Waiting for the end of a thread is called **joining**. `std::jthread` joins by itself; the j stands for that. You can also call `helper.join()` earlier.

You will meet the older `std::thread` in other people's code. It does not join by itself. If it is destroyed without `join()`, the program ends with `terminate called without an active exception`. Use `std::jthread`.

## See it in C++

`demos/slow_client.cpp` rebuilds module 08's problem in one program. A silent client connects first and says nothing for three seconds. A polite client comes 200 ms later and measures its waiting time. The server is an echo server, once with one thread and once with a thread per client.

```cpp
// Module 08's problem, measured. A silent client connects first, a polite one second.
//   slow_client          one thread serves both, one after the other
//   slow_client threads  every client gets a thread of its own
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

// Sends everything back until the client hangs up. The descriptor belongs to this function.
void echo(nk::UniqueFd client) {
  std::array<std::uint8_t, 512> buffer;
  while (true) {
    const std::size_t count = nk::recv_some(client.get(), buffer);   // a silent client: wait HERE
    if (count == 0) return;
    nk::send_all(client.get(), std::span(buffer).first(count));
  }
}

// Connects, says nothing for three seconds, hangs up.
void silent_client(std::uint16_t port) {
  const nk::UniqueFd server = nk::tcp_connect("127.0.0.1", port);
  std::this_thread::sleep_for(3s);
}

// Comes a little later, says hello and measures how long the answer takes.
void polite_client(std::uint16_t port) {
  std::this_thread::sleep_for(200ms);
  const nk::UniqueFd server = nk::tcp_connect("127.0.0.1", port);
  const auto start = Clock::now();
  nk::send_all(server.get(), nk::as_bytes("hello\n"));
  std::array<std::uint8_t, 64> answer;
  nk::recv_some(server.get(), answer);
  const std::chrono::duration<double, std::milli> waited = Clock::now() - start;
  std::cout << "polite client: answer after " << waited.count() << " ms\n";
}

int main(int argc, char** argv) {
  const bool use_threads = argc > 1 && std::string(argv[1]) == "threads";
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const std::uint16_t port = nk::local_port(listener.get());

  std::jthread silent(silent_client, port);   // starts running at once
  std::jthread polite(polite_client, port);

  std::vector<std::jthread> helpers;
  for (int i = 0; i < 2; ++i) {
    nk::Accepted client = nk::tcp_accept(listener.get());
    if (use_threads) {
      helpers.emplace_back(echo, std::move(client.fd));   // a new thread runs echo()
    } else {
      echo(std::move(client.fd));                         // this thread runs echo()
    }
  }
}   // every jthread's destructor waits here until its thread has finished
```

- `echo` takes the `UniqueFd` by value, so the connection belongs to this function. When it returns, the connection is closed. No other thread has to think about it.
- The clients are threads too: `silent` and `polite`. That saves you two extra SSH windows. `silent_client` and its argument `port` go into the constructor.
- In the loop, only one line differs. `echo(...)` called directly occupies the main thread. `helpers.emplace_back(echo, ...)` builds a `std::jthread` inside the vector, and the main thread goes straight back to `tcp_accept`.
- At the end of `main` the objects are destroyed in reverse order. First the vector with the helpers joins its threads, then `polite`, then `silent`. `main` cannot end before they are finished.

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m12-threads -B build/m12
pi@sentinel:~/course/code $ cmake --build build/m12 -j2
pi@sentinel:~/course/code $ ./build/m12/slow_client
polite client: answer after 2800.18 ms
pi@sentinel:~/course/code $ ./build/m12/slow_client threads
polite client: answer after 0.3379 ms
```

These numbers were recorded on a PC. On the Pi the second one will be a little larger. The first one will not: 3 seconds of silence minus the 200 ms head start, on any machine. More speed would not have helped, and one more thread did.

## Two traps right at the start

**An exception must not leave a thread.** In `main` you can put a `try` around everything. That `try` does not see exceptions from another thread. If one leaves the thread's function, the whole program ends. A thread that talks to clients therefore needs its own `try`, inside its function.

**References must live long enough.** A new thread may use an object of yours through a reference. Then the object must exist until the thread has finished. The usual tool is order: declare the object first and the `jthread` after it. The thread is then destroyed, and joined, before the object.

> **Coming from C#:** Three habits mislead here. `new Thread(...)` waits for `Start()`; a `std::jthread` runs at once. A C# lambda keeps its captured variables alive; a C++ lambda with `[&]` only points at them, and they can be gone. And `await` gives the thread back while it waits, but `recv_some()` does not. It keeps its thread, asleep, until data comes.

> **Common mistake:** `std::jthread helper(...)` inside the loop's body, without the vector. At the closing brace the destructor waits for the thread, and you are back at one client at a time.

## On the breadboard: blink while you type

`demos/blink_and_type.cpp` does two jobs that both consist of waiting:

```cpp
// Two jobs at once: one thread blinks the yellow LED while another waits for the keyboard.
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include "nk/bench.hpp"

using namespace std::chrono_literals;

void blink(nk::OutputPin& led, int times) {
  for (int i = 0; i < times; ++i) {
    led.set(true);
    std::this_thread::sleep_for(300ms);
    led.set(false);
    std::this_thread::sleep_for(300ms);
  }
}

int main() {
  nk::Bench bench = nk::open_bench();
  std::jthread blinker([&bench] { blink(*bench.yellow, 8); });

  std::cout << "What is your name? " << std::flush;
  std::string name;
  std::getline(std::cin, name);   // this thread waits here, and the LED keeps blinking
  std::cout << "Hello " << name << ". Waiting for the blinker to finish." << std::endl;
}   // destroyed in reverse order: first blinker (waits for its thread), then bench
```

`bench` is declared before `blinker`, so the LED outlives the thread that uses it. The lambda captures `bench` by reference: that is allowed because of this order.

Why the lambda? `std::jthread blinker(blink, *bench.yellow, 8);` looks shorter, but the compiler refuses it: `std::jthread arguments must be invocable after conversion to rvalues`. A thread gets its own copy of every argument, and `blink` wants a reference to your LED, not to a copy. Inside the lambda you call `blink` yourself, so the reference is an ordinary one.

> **On the bench:** Run `./build/m12/blink_and_type` and type your name slowly. The yellow LED blinks on, undisturbed. Press Enter early: the program says hello, then waits for the last blink. Without the breadboard, `NK_SIM=1 ./build/m12/blink_and_type` prints the blinking as text.

## Check yourself

1. `slow_client threads` is running and both clients are connected. How many threads does the process have?
<details><summary>Answer</summary>Five: the main thread, the two clients, and two helpers running <code>echo</code>.</details>

2. You declare <code>std::jthread worker([&] { use(sensor); });</code> and in the next line <code>Tmp102 sensor(bus);</code>. The compiler complains. You swap the two lines. Why is the new order also right at run time?
<details><summary>Answer</summary>Objects are destroyed in reverse order. <code>worker</code> goes first and waits for its thread. Only then does <code>sensor</code> disappear.</details>

3. A program calculates one long checksum. Would a second thread make it faster?
<details><summary>Answer</summary>Only if the work can be divided, and a core is free. The server gained because its threads mostly wait.</details>

## Recap

- A thread is a second walk through your code. It shares all memory with the others and has its own stack.
- `std::jthread` starts in its constructor and joins in its destructor.
- One thread per client keeps a silent client from blocking the others.

All threads share the same objects. That is convenient, and it is dangerous. In the next lesson two threads change the same number, and the result is wrong.
