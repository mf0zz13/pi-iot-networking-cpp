# What can go wrong, and what is worth trying

**Where we are.** In module 22 you built Sentinel, installed it as a service and went through your list R1 to R12. Everything passed. But all of those tests had friendly partners: a broker that was there, or one that was not there. Real networks have many more ways to misbehave. In this module you break your device on purpose, before the world does it by accident.

## The driving test on a dry road

Suppose you learned to drive on one dry afternoon, on an empty road. You passed. What do you know about ice? Nothing, and the honest thing is to say so. A driving school for bad weather has a wet, slippery track. There you can skid on purpose, at 30, with nobody in the way.

> **Key term — fault injection:** causing a fault on purpose, at a time and in a dose that you choose, to see how the system reacts.

The important words are "that you choose". Your router will restart some night at three, and you won't be watching. If *you* restart it, you have a prediction, the journal open, and a finger on the undo button.

## First the prediction

A fault without a prediction is only noise. Write down three things before you touch anything:

1. **The fault.** One sentence, one change. "The line goes silent for 20 seconds."
2. **What must happen.** Take it from the requirements. "R9: red and yellow within 30 seconds, then green by itself. R2: no reading is missing."
3. **How I will see it.** "Journal, LEDs, and the list of all readings at the broker."

If the result differs from the prediction, you have learned something. Either the device is wrong, or your picture of it. Both are worth knowing.

## Which faults?

There are endless ways to fail, and your evenings are not endless. Give every idea points for three questions, 1 to 3 each, and multiply:

- **Likely?** Will it happen in the first year?
- **Silent?** 3 means nobody notices. A crash is loud. A wrong value is silent.
- **Expensive?** 3 means lost data or a journey to the device.

| Fault | Everyday cause | Likely | Silent | Expensive | Points |
|---|---|---|---|---|---|
| line goes silent | router restarts, Wi-Fi gap | 3 | 3 | 2 | 18 |
| connection cut | broker restarts | 3 | 1 | 2 | 6 |
| nobody at the port | broker is down | 3 | 1 | 2 | 6 |
| slow, small pieces | mobile network, full line | 3 | 2 | 1 | 6 |
| bytes damaged | bad memory in a box on the way | 1 | 3 | 3 | 9 |
| power off | somebody needs the socket | 3 | 1 | 3 | 9 |
| card full | a log that grows | 1 | 3 | 3 | 9 |
| meteorite | – | 1 | 1 | 3 | 3 |

The points are yours to argue about. The order they give is what counts: silence first. The table also shows what most people test, which is the cut, and that is the easy one.

> **Common mistake:** Injecting only the faults for which you have written code. You thought of those already. The good candidates are the ones where you have to say: "I'm not sure what happens then."

> **Pi 4B limit:** Two lines in the table exist because of this board. The Pi has no power button and no battery, so "off" always means a pulled plug in the middle of something. And its storage is a microSD card, which suffers when that happens during a write. That is why "power off" gets 3 for expensive.

## Five faces of a broken line

Five of the faults happen on the network. Before you order them, you should know how each one looks from the inside. The surprise is how different they look.

```text
 the client calls    refuse   nobody listens
                     reset    "this is over", at once
                     end      "I have finished", politely
                     silence  nothing at all
                     damage   an answer, but a wrong one
```

You know the reset from module 18: a TCP segment with the RST flag. So far only accidents produced it. Now you want it on purpose, and there is a socket option for that.

> **Key term — SO_LINGER:** a socket option that says what `close()` does with data that is still on its way. Switched on with a time of 0, it means: throw everything away and send RST instead of the polite FIN.

## See it in C++

`demos/five_faces.cpp` plays both sides. The server breaks the connection in five ways, and the client reports what it notices and how long that took.

```cpp
// Five ways in which a connection can fail, seen from the client's side. All on this Pi.
#include <sys/socket.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <system_error>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

enum class Fault { Refuse, Reset, PoliteEnd, Silence, Damage };

// The server's side of the accident.
void break_it(Fault fault, nk::UniqueFd& connection) {
  if (fault == Fault::Reset) {
    const linger at_once{1, 0};   // on close: do not wait, do not say goodbye, send RST
    ::setsockopt(connection.get(), SOL_SOCKET, SO_LINGER, &at_once, sizeof at_once);
    connection.reset();
  } else if (fault == Fault::PoliteEnd) {
    connection.reset();
  } else if (fault == Fault::Damage) {
    std::string answer = R"({"value":21.5})";
    answer[9] ^= 0x01;            // one bit
    nk::send_all(connection.get(), nk::as_bytes(answer));
  }                               // Silence: we do nothing, and that is the fault
}

// What the client notices: a sentence.
std::string look(Fault fault) {
  try {
    nk::UniqueFd door = nk::tcp_listen(0);
    const std::uint16_t port = nk::local_port(door.get());
    if (fault == Fault::Refuse) door.reset();
    const nk::UniqueFd client = nk::tcp_connect("127.0.0.1", port);
    nk::set_io_timeout(client.get(), 1500ms);
    nk::UniqueFd server = nk::tcp_accept(door.get()).fd;
    break_it(fault, server);
    std::array<std::uint8_t, 100> buffer;
    const std::size_t count = nk::recv_some(client.get(), buffer);
    if (count == 0) return "recv returned 0";
    return "received " + nk::to_text(nk::ByteView(buffer).first(count));
  } catch (const std::system_error& problem) {
    return problem.code().message();
  }
}

int main() {
  const std::pair<const char*, Fault> cases[] = {{"refuse", Fault::Refuse},
                                                 {"reset", Fault::Reset},
                                                 {"polite end", Fault::PoliteEnd},
                                                 {"silence", Fault::Silence},
                                                 {"damage", Fault::Damage}};
  for (const auto& [name, fault] : cases) {
    const auto start = Clock::now();
    const std::string seen = look(fault);
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
    std::cout << std::left << std::setw(11) << name << std::right << std::setw(5) << took.count()
              << " ms   " << seen << "\n";
  }
}
```

- `linger at_once{1, 0}` has two fields: on or off, and the seconds to wait. `connection.reset()` is our `UniqueFd` closing the descriptor. The name is a coincidence.
- `answer[9] ^= 0x01` flips one bit with XOR from module 04. Byte 9 is the first digit of the number.
- For "refuse", the client never gets past `tcp_connect`. The exception ends the function there.
- `break_it` has no branch for silence. Silence is what a server does when nobody has written any code for it.

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m23-capstone-prove -B build/m23
pi@sentinel:~/course/code $ cmake --build build/m23 -j2
pi@sentinel:~/course/code $ ./build/m23/five_faces
refuse         0 ms   Connection refused
reset          0 ms   Connection reset by peer
polite end     0 ms   recv returned 0
silence     1525 ms   Resource temporarily unavailable
damage         0 ms   received {"value":31.5}
```

(The first build takes a few minutes. It includes the whole device from module 22 again.)

Read it from top to bottom. The first three tell you at once that something is wrong. You get an error or an end, and your code from module 14 takes over.

Silence tells you nothing. The 1.5 seconds are our own time limit from `set_io_timeout`. Without a limit, this line of the program would still be waiting. That is the reason for the keep-alive in MQTT.

And damage? The server sent 21.5. The client got 31.5, in perfect JSON, with no error of any kind. No limit and no error handling can help here. Only somebody who checks the bytes themselves can: a CRC as in your spool, or TLS.

> **On the bench:** Look at the running device from module 22 and predict, for each of the five, which LEDs you would see and after how many seconds. Write it down. In the lab you will order every one of them and compare. (No breadboard? Every program in this module also runs with `NK_SIM=1`.)

> **Safety:** Break only what is yours: your Pi, your broker, your network. A proxy that damages traffic is a tool for your own bench and has no business on anybody else's line.

## Check yourself

1. TCP has a checksum in every segment. How can damaged bytes reach a program at all?

<details><summary>Answer</summary>The checksum is calculated anew at every end of a TCP connection, and it is weak: 16 bits. If a box in the middle ends the connection and opens a new one, a mistake inside that box gets a correct checksum. Our proxy will be such a box.</details>

2. You pull the network cable of the Pi for 5 seconds and plug it back in. The device shows no reaction. Is that a failed experiment?

<details><summary>Answer</summary>No. TCP repeats lost segments, and the keep-alive of 30 seconds was not over. "Nothing happens" is a fine prediction for a short gap. You only have to make it <em>before</em>.</details>

3. Which would you inject first: a fault with the points 3 × 1 × 3 or one with 2 × 3 × 2?

<details><summary>Answer</summary>The second: 12 against 9. It is silent, so without the experiment you would perhaps never hear of it.</details>

## Recap

- Inject faults at a time you choose, and write down the prediction first.
- Rank by likely, silent and expensive. Silent faults deserve more attention than loud ones.
- Seen from a program, a broken line has five faces. Silence and damage give no error message.

You know what to order. Next, you build the kitchen: a proxy that serves all five.
