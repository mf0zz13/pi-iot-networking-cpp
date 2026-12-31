# Ask again: timeouts, retries and matching answers

**Where we are.** Lesson 3 let you see loss, and sequence numbers told you about it afterwards. When you ask a question, you cannot wait for "afterwards". You need an answer now, and all you may get is silence.

## A bad line

You ask someone on a bad line: "What is the temperature?" Nothing. What happened?

```text
 1.  question ----X                     (lost on the way)

 2.  question ----------> thermometer
              X---------- answer        (answer lost)

 3.  question ----------> thermometer
     ...gave up already
              <---------- answer        (too late)
```

From your side, all three look the same. So you do what everybody does: you ask again. That leads to three questions, and each one needs a decision.

| Question | Decision |
|---|---|
| How long do I wait? | the **timeout** |
| How often do I ask? | the number of **tries** |
| Which question does this answer belong to? | an **id** in the question, repeated in the answer |

> **Key term — retry:** sending the same request again because no answer came within the timeout.

## Choosing the numbers

**Timeout.** It must be longer than a normal answer needs, or you ask twice for nothing. In a home network an answer takes a few milliseconds, and on Wi-Fi sometimes tens. 200 ms is comfortable.

**Tries.** Both the question and the answer must get through. Suppose each datagram is lost with a chance of 25 %, whatever happens to the others, and none is late. Then one try works in 0.75 × 0.75 = 56 % of the cases, and fails in 44 %. Four tries all fail in 0.44⁴, about 4 % of the cases. Real losses often come together, so take this as a guide and not as a promise. On a normal network, where perhaps 1 % is lost, four failures in a row are so rare that something else must be wrong. After that, more tries do not help. Tell the user.

## The id

Without an id, case 3 is dangerous. You ask question 1, give up, and ask question 2. Now the late answer to question 1 arrives, and you take it for the answer to 2. From then on, every answer belongs to the question before.

```visual
file: late-answer.html
caption: The same late answer, without and with an id. Choose what the datagrams carry.
text: On the left stands what you can know, on the right what really happened. You ask question 1. The thermometer answers, but answer 1 is slow, and you see only silence. You give up on it, and ask question 2. While you wait for answer 2, a datagram arrives. It is the late answer 1.
  Without an id, nothing says that it is late, so you take it for answer 2. You ask question 3. Now answer 2 arrives, and you take it for answer 3. From then on every answer belongs to the question before.
  With an id, the datagram carries id 1, and you wait for id 2. You ignore it and keep waiting, but only for the time that is left. The answer with id 2 arrives before that time is up, and you take it. Only now do you ask question 3.
  The first two questions and answers travel at exactly the same times in both cases. Only what you can read in the datagram is different.
  The picture is a simulation: ask_again always sends an id, so it cannot show the first case.
```

With an id, the rule is short: an answer with another id is not for me. Keep waiting.

"Keep waiting" has a trap. How long? If each wrong datagram starts a fresh wait of 200 ms, then somebody who sends you rubbish every 100 ms keeps you waiting for ever. So calculate **one end time** when you ask, and only wait for the time that is left.

## Asking twice must be harmless

In case 2 the thermometer received the question twice. It read the sensor twice, and no harm was done. Now imagine the request is "switch the red LED over: on if it is off, off if it is on". Asked twice, nothing seems to have happened.

> **Key term — idempotent:** a request that has the same effect whether it is carried out once or several times. "Red on" is idempotent. "Toggle red" is not.

If you repeat requests, make them idempotent. Say what the state should *be*, not how it should change. If that is impossible, the server has to remember the ids that it has already dealt with.

## See it in C++

```cpp
// A question and its answer over UDP, with a time limit, repeats and a number on each question.
//   ask_again serve PORT                   the thermometer (uses the breadboard's sensor)
//   ask_again ask ADDRESS PORT COUNT       asks COUNT questions
// Question: u32 id.   Answer: u32 id | i32 thousandths of a degree.
#include <poll.h>
#include <sys/socket.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>

#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

constexpr int max_tries = 4;
constexpr milliseconds patience{200};

nk::UniqueFd open_socket() {
  nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  return fd;
}

void send(int fd, const nk::SocketAddress& to, nk::ByteView data) {
  const std::string what = "send to " + to.to_string();
  if (::sendto(fd, data.data(), data.size(), 0, to.data(), to.length) < 0) nk::throw_errno(what);
}

void serve(std::uint16_t port) {
  nk::Bench bench = nk::open_bench();
  const nk::UniqueFd fd = open_socket();
  const nk::SocketAddress own = nk::resolve("127.0.0.1", port, SOCK_DGRAM).front();
  const std::string what = "bind " + own.to_string();   // before the call: it may change errno
  if (::bind(fd.get(), own.data(), own.length) < 0) nk::throw_errno(what);
  std::cout << "thermometer on " << own.to_string() << std::endl;
  while (true) {
    std::uint8_t question[5];   // one byte more than a question, so that a longer datagram shows
    nk::SocketAddress from;
    from.length = sizeof from.storage;
    const ssize_t n = ::recvfrom(fd.get(), question, sizeof question, 0,
                                 reinterpret_cast<sockaddr*>(&from.storage), &from.length);
    if (n < 0) nk::throw_errno("recvfrom");
    if (n != 4) continue;   // not a question: say nothing
    const std::uint32_t id = nk::ByteReader(nk::ByteView(question, 4)).u32();
    const auto thousandths = static_cast<std::int32_t>(std::lround(bench.temperature->read().value * 1000));
    std::cout << "question " << id << std::endl;
    send(fd.get(), from,
         nk::ByteWriter().u32(id).u32(static_cast<std::uint32_t>(thousandths)).view());
  }
}

// Waits for the answer to question `id`, at most until `deadline`.
std::optional<double> wait_for_answer(int fd, std::uint32_t id, Clock::time_point deadline) {
  while (true) {
    // Calculate the rest of the time again in every round. A wrong answer must not buy more time.
    const auto left = std::chrono::ceil<milliseconds>(deadline - Clock::now());
    if (left.count() <= 0) return std::nullopt;
    pollfd waiter{fd, POLLIN, 0};
    const int ready = ::poll(&waiter, 1, static_cast<int>(left.count()));
    if (ready < 0) nk::throw_errno("poll");
    if (ready == 0) return std::nullopt;

    std::uint8_t answer[9];   // one byte more, for the same reason
    const ssize_t n = ::recvfrom(fd, answer, sizeof answer, 0, nullptr, nullptr);
    if (n < 0) nk::throw_errno("recvfrom");
    if (n != 8) continue;
    nk::ByteReader reader(nk::ByteView(answer, 8));
    const std::uint32_t answered = reader.u32();
    if (answered == id) return nk::sign_extend(reader.u32(), 32) / 1000.0;
    std::cout << "  (ignored a late answer to question " << answered << ")\n";
  }
}

void ask(const nk::SocketAddress& to, std::uint32_t count) {
  const nk::UniqueFd fd = open_socket();
  for (std::uint32_t id = 1; id <= count; ++id) {
    std::optional<double> answer;
    int tries = 0;
    while (!answer && tries < max_tries) {
      ++tries;
      send(fd.get(), to, nk::ByteWriter().u32(id).view());
      answer = wait_for_answer(fd.get(), id, Clock::now() + patience);
    }
    std::cout << "question " << id << ": ";
    if (answer) std::cout << *answer << " C after " << tries << (tries == 1 ? " try\n" : " tries\n");
    else std::cout << "gave up after " << tries << " tries\n";
  }
}

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  try {
    if (mode == "serve" && argc == 3) {
      serve(static_cast<std::uint16_t>(std::stoi(argv[2])));
    } else if (mode == "ask" && argc == 5) {
      ask(nk::resolve(argv[2], static_cast<std::uint16_t>(std::stoi(argv[3])), SOCK_DGRAM).front(),
          static_cast<std::uint32_t>(std::stoul(argv[4])));
    } else {
      std::cerr << "usage: ask_again serve PORT | ask ADDRESS PORT COUNT\n";
      return 2;
    }
  } catch (const std::exception& problem) {
    std::cerr << "ask_again: " << problem.what() << "\n";
    return 1;
  }
}
```

The client is where the thinking is:

- `ask` sends the same id on every try. A slow answer to the first try is then still welcome during the second.
- `deadline` is calculated once per try, with the `steady_clock`, which only runs forwards. `wait_for_answer` works out `left` in every round of its loop.
- `std::chrono::ceil<milliseconds>` rounds up. `poll` counts in whole milliseconds. Rounded down, a rest of 0.4 ms would become 0, and `wait_for_answer` would give up before the deadline.
- A datagram with the wrong size is ignored with `continue`. So is one with the wrong id, and only that one prints a line. Both leave the deadline as it is. For `ask`, an ignored datagram is therefore the same as silence.
- Both buffers have room for one byte more than we expect. `recvfrom` cuts off what does not fit and does not say so (lesson 1). With exactly 8 bytes of room, an answer of 9 bytes would look like a correct one.
- The id is 4 bytes, and the value is the i32 in thousandths from the SNP telemetry in module 09.

The server is short, because it keeps no list of clients. It reads a question, answers to the address it came from, and forgets both.

## What the demo leaves out

`wait_for_answer` is short because it treats two rare events badly. A function that others will use has to treat them well:

| Event | What the demo does | What it should do |
|---|---|---|
| a signal interrupts `poll` or `recvfrom` (`EINTR`, module 07) | throws | go back to the top of the loop |
| `poll` said "readable", but the datagram is gone | waits in `recvfrom`, perhaps for ever | go back to the top of the loop |

The first one can only happen here in a program that has asked for signals, and the demo has not. (In module 07, Ctrl-Z and `fg` were enough to interrupt `recv`. That socket had a time limit. This one has none: the limit stands in `poll`, and Linux starts that call again by itself.) But your toolbox cannot know who will use it.

The second one sounds impossible. How can a datagram be there, and then not? `poll` only gives you a hint about this moment. It does not reserve anything. The kernel may find afterwards that the datagram was damaged on the way, and throw it away. Or a second program that shares the socket was faster. The manual page `man 2 select` warns of this under BUGS.

The cure is the flag from lesson 3. With `MSG_DONTWAIT`, `recvfrom` returns `EAGAIN` instead of waiting:

```text
 loop:  time left  -->  poll  -->  recvfrom, MSG_DONTWAIT
  ^                      |            |
  |<------- EINTR -------+            +--> a datagram: done
  |                                   |
  |<------- EINTR or EAGAIN ----------+
```

Every arrow back leads to "time left". Because the deadline is fixed, going round again is harmless: each round has less time than the one before. You will write this loop in the lab.

## Run it

The server first. It uses the TMP102 on your breadboard, or the processor's sensor if there is none:

```text
pi@sentinel:~/course/code $ ./build/m10/ask_again serve 7020
```

In a second session, without any trouble in between:

```text
pi@sentinel:~/course/code $ ./build/m10/ask_again ask 127.0.0.1 7020 2
question 1: 21 C after 1 try
question 2: 21.209 C after 1 try
```

(The outputs here were made with the simulated sensor. Yours show the real temperature.) Now put the bad network in between, in a third session, and ask through it:

```text
pi@sentinel:~/course/code $ ./build/m10/lossy_relay 7030 127.0.0.1 7020 25 10 15 1
```

```text
pi@sentinel:~/course/code $ ./build/m10/ask_again ask 127.0.0.1 7030 6
question 1: 21.618 C after 2 tries
question 2: 22 C after 3 tries
  (ignored a late answer to question 2)
  (ignored a late answer to question 2)
question 3: 22.486 C after 4 tries
question 4: 22.732 C after 4 tries
  (ignored a late answer to question 4)
question 5: 22.902 C after 3 tries
question 6: 22.956 C after 1 try
```

The relay was set to drop each datagram with a chance of 25 %. In this run it dropped 9 of 29, and doubled or held back others. All six questions still have the right answer. Two of them needed all four tries, so the next one may well fail. Without the id, `question 3` would have received the temperature that belongs to question 2. It would have looked perfectly normal.

The server's window shows `question 3` three times. It was asked four times, one was lost, and the server answered the other three without knowing that they were repeats.

Your run may look different, even with seed 1. The seed fixes the order of the dice, but not which datagram gets which roll. If a question and an answer reach the relay at almost the same moment, they can change places, and from there on everything is different. In some of our own runs, question 4 failed after 4 tries.

Last, ask on a port where nobody listens:

```text
pi@sentinel:~/course/code $ ./build/m10/ask_again ask 127.0.0.1 7999 1
question 1: gave up after 4 tries
```

It takes 0.8 seconds and tells you nothing about the reason. No server, a cable pulled out, or four times bad luck: for our client it is all silence.

> **Common mistake:** Retrying without a limit and without a pause. If the server is down because it is overloaded, a hundred clients that repeat as fast as they can will keep it down. Wait for the timeout, and stop after a few tries.

> **Pi 4B limit:** Your Pi has no clock that keeps running without power, so after a start its time can be wrong, and can jump when the network corrects it. A deadline from the ordinary clock could then lie an hour in the future. That is why all waiting in this course uses `steady_clock`, which never jumps.

> **On the bench:** Warm the TMP102 as in module 05: breathe on it, or touch the top of the small black chip with a clean, dry finger, and no pins or wires. Ask ten questions through the relay meanwhile. The values rise, and they stay in the right order. Then stop the relay with Ctrl-C, start it with a drop rate of 50, and see how often the client gives up.

When you are done, stop the relay **and the server** with Ctrl-C. The relay keeps its port, and the server keeps the breadboard: no other program can open it until the server ends.

## Check yourself

1. The timeout is 200 ms and the answer always takes 250 ms. What happens with our client?

<details><summary>Answer</summary>It works, after 2 tries. The answer to the first try arrives 50 ms into the second one, and has the right id. But every question is asked twice, so the timeout is too short for this network.</details>

2. Why is the deadline not calculated inside the loop of `wait_for_answer`?

<details><summary>Answer</summary>Every wrong datagram would then buy another full wait. Somebody who sends rubbish often enough could keep the client in the loop for ever.</details>

3. Which of these may be repeated without worry: "set the interval to 5 s", "add one to the counter", "send me your name"?

<details><summary>Answer</summary>The first and the third. The second changes something each time it is carried out.</details>

## Recap

- Silence can mean a lost question, a lost answer or a late one. Wait, repeat, and give up after a few tries.
- Put an id into the question, and ignore answers with another id, without extending the deadline.
- Repeat only requests that are harmless when they are carried out twice.

One thing is still typed in by hand: the address. The last lesson gets rid of it.
