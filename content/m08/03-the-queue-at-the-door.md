# The queue at the door

**Where we are.** After `bind` and `listen` the door is open (lesson 1). Your program hasn't greeted anybody yet, because the call for that is still missing. In this lesson we leave it out on purpose, and let visitors come all the same. What happens to them explains half of the puzzles that you will have with servers.

## The bench in the corridor

In front of your office there is a bench. The caretaker sees a visitor, says "please take a seat, they know that you are here", and the visitor sits down. You haven't looked up from your desk. If the bench is full, the caretaker says nothing at all to the next one. That visitor stands in front of the building and asks again a little later.

The caretaker is the kernel again. After `listen` it takes the calls **by itself**. It does the whole three-way handshake from module 06, and puts the finished connection into a queue. Your program is not asked and doesn't notice.

> **Key term — backlog:** the second argument of `listen()`. With it you ask for a length of the queue, in which finished connections wait until your program takes them out. It is a request, and no exact number of seats.

```text
 visitors            kernel            your program
                +--------------+
 connect() ---> | [ 1 ] [ 2 ]  | - - ->  busy, or asleep,
                |  the queue   |         or not written yet
 connect() -X   +--------------+
   no answer      full: backlog
```

So a `connect` that succeeds says less than you may think. It says that there is a listening socket. Whether there is a program behind it that does its work, it doesn't say.

## See it in C++

From now on the calls of lesson 1 are a function of their own, `open_door` in `demos/door.hpp`:

```cpp
// One function that opens a door for visitors: the calls of lesson 1 in one piece.
#pragma once
#include <arpa/inet.h>   // htons(), htonl()
#include <netinet/in.h>  // sockaddr_in
#include <sys/socket.h>  // socket(), bind(), listen()

#include <charconv>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

#include "nk/error.hpp"
#include "nk/ipv4.hpp"
#include "nk/unique_fd.hpp"

// The whole text must be a number in this range. (From module 07.)
inline int parse_number(std::string_view text, int lowest, int highest) {
  int value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, value);
  if (error != std::errc{} || stopped_at != end || value < lowest || value > highest) {
    throw std::invalid_argument("\"" + std::string(text) + "\" is not a number from " +
                                std::to_string(lowest) + " to " + std::to_string(highest));
  }
  return value;
}

inline nk::UniqueFd open_door(const std::string& ip, const std::string& port, int backlog = 64) {
  const auto address = nk::Ipv4Addr::parse(ip);
  if (!address) throw std::invalid_argument("\"" + ip + "\" is not an IPv4 address");
  sockaddr_in mine{};
  mine.sin_family = AF_INET;
  mine.sin_port = htons(static_cast<std::uint16_t>(parse_number(port, 0, 65535)));
  mine.sin_addr.s_addr = htonl(address->value);

  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  const int on = 1;   // lesson 9 explains this option. Until then it saves you a minute of waiting
  if (::setsockopt(fd.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) != 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  const std::string what = "bind " + ip + ":" + port;   // before the call: it may change errno
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0) {
    nk::throw_errno(what);
  }
  if (::listen(fd.get(), backlog) != 0) nk::throw_errno("listen");
  return fd;
}
```

You know every line, except the option `SO_REUSEADDR`. It has its reason, and lesson 9 gives it to you. Until then it only makes your experiments more pleasant.

`demos/full_house.cpp` opens a door and then does nothing:

```cpp
// Opens a door, and never lets anybody in. The kernel lets them queue all the same.
//   full_house PORT BACKLOG    for example: full_house 5050 1
#include <exception>
#include <iostream>

#include "door.hpp"

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: full_house PORT BACKLOG\n";
    return 2;
  }
  try {
    const nk::UniqueFd door = open_door("127.0.0.1", argv[1], parse_number(argv[2], 0, 4096));
    std::cout << "the door is open, and nobody is at the desk  (press Enter)" << std::flush;
    std::cin.get();
  } catch (const std::exception& problem) {
    std::cerr << "full_house: " << problem.what() << "\n";
    return 1;
  }
}
```

There is no line in it that has to do with a visitor. Keep that in mind when you see the output.

## Run it

Window A, with a backlog of only 1:

```text
$ ./build/m08/full_house 5050 1
the door is open, and nobody is at the desk  (press Enter)
```

In window B we send four visitors into the background, with `&`. The new option `-d` tells `nc` not to read the keyboard. A visitor in the background has none:

```text
$ for i in 1 2 3 4; do nc -d -v 127.0.0.1 5050 & sleep 0.2; done
Connection to 127.0.0.1 5050 port [tcp/*] succeeded!
Connection to 127.0.0.1 5050 port [tcp/*] succeeded!
```

(The shell also prints a number for each background program. We leave these lines out.) Two visitors report success. Now ask the kernel, first for the door, then for the visitors:

```text
$ ss -tln 'sport = :5050'
State  Recv-Q Send-Q Local Address:Port Peer Address:Port
LISTEN 2      1          127.0.0.1:5050      0.0.0.0:*
$ ss -tn 'dport = :5050'
State    Recv-Q Send-Q Local Address:Port  Peer Address:Port
ESTAB    0      0          127.0.0.1:45968    127.0.0.1:5050
ESTAB    0      0          127.0.0.1:45980    127.0.0.1:5050
SYN-SENT 0      1          127.0.0.1:45988    127.0.0.1:5050
SYN-SENT 0      1          127.0.0.1:46004    127.0.0.1:5050
```

In a line with `LISTEN` the two numbers have a meaning of their own: `Recv-Q` is how many are waiting, and `Send-Q` is the backlog that you asked for. Two are waiting, although we asked for one. We did the same with a backlog of 0:

| You ask for (`Send-Q`) | Visitors | Waiting (`Recv-Q`) | Left outside |
|---|---|---|---|
| 0 | 4 | 1 | 3 |
| 1 | 4 | 2 | 2 |

Linux leaves a visitor outside only when *more* are waiting than you asked for. So one more than your number gets in, and even with 0 there is one seat. That is what our Pi does. It is no promise: in one of our runs two visitors came at the same instant, and both got the last seat. Other systems count in their own way. So choose the backlog as "about this many", and never build on the exact number.

The other two are in the state `SYN-SENT`: "can we talk?" is sent, and no answer has come. The kernel at the door ignores them as long as the bench is full. Their own kernel asks again, every second at first, and then after longer and longer pauses.

Press Enter in window A. The door closes, and at their next attempt the two that were still outside get a clear answer:

```text
nc: connect to 127.0.0.1 port 5050 (tcp) failed: Connection refused
nc: connect to 127.0.0.1 port 5050 (tcp) failed: Connection refused
```

The two on the bench had already reported success. Their `nc` ends as well, without a word. `full_house` never knew that they were there.

## They can even talk

Do it once more, with a longer bench and a single visitor. The first `full_house` has ended with your Enter, so the port is free. A: `./build/m08/full_house 5050 64`. B: `nc 127.0.0.1 5050`, type `is anybody there?` and Enter. Then look, in window C, at the server's end of this conversation:

```text
$ ss -tn 'sport = :5050'
State Recv-Q Send-Q Local Address:Port  Peer Address:Port
ESTAB 18     0          127.0.0.1:5050    127.0.0.1:42518
```

18 bytes have arrived: the question, and the Enter key. They lie in the kernel, in the receive buffer of a connection that no program has seen yet. You know the sentence from module 07: accepted is not delivered. Here you see it from the other side. End `full_house` with Enter.

```visual
file: two-seats.html
caption: Four visitors, a queue with two seats, and a program that does nothing. Watch the lowest box while visitors 1 and 2 are told "yes".
text: At the top are four visitors, each with the state of their call. In the middle is the kernel at port 5050 with two seats, the word "listening", and the two numbers from ss: Recv-Q, how many are waiting, and Send-Q, the backlog. At the bottom is your program full_house, which waits for the Enter key and knows of nobody. The backlog is 1.
  Step 1: visitor 1 knocks. The kernel says yes by itself and gives the visitor a seat. The state is ESTAB, and Recv-Q is 1.
  Step 2: visitor 2 gets the second seat, because Linux lets in one more than we asked for. Recv-Q is 2, Send-Q is 1.
  Step 3: visitor 3 asks "can we talk?". The queue is full, and there is no answer. The state is SYN-SENT.
  Step 4: visitor 4 gets no answer either. Visitor 3 has asked again.
  Step 5: you press Enter, and the program ends. The mark says "closed", and the two on the seats are gone: their calls have ended. 3 and 4 ask once more and now get an answer, "refused".
  Up to step 4 nothing has changed in the box of your program. And a full queue is silent, while a closed door says no. The picture is a simulation of the run above, with the visitors one after the other.
```

## How long should the bench be?

> **Common mistake:** Taking the backlog for the largest number of visitors. It counts only those who are **waiting**. Whoever has been called in doesn't sit on the bench any more. A server with a backlog of 5 can talk to hundreds.

In this course we take 64. An empty seat costs nothing, and a short crowd finds room. The kernel cuts larger numbers down to a limit of its own, 4096 on our Pi.

A longer bench doesn't make you work faster, though. Lesson 10 comes back to that.

> **Pi 4B limit:** Every visitor on the bench costs memory in the kernel, together with the bytes that they have sent already. On a small device a long queue is no kindness. The hundredth in line has probably given up by the time you call.

> **On the bench:** Stop a server on purpose and see that nobody notices. Start `./build/m08/full_house 5050 64` and pause it with Ctrl-Z. Then connect from window B with `nc -v 127.0.0.1 5050`. What does it report, and who said so? (Wake the program with `fg`, and end it with Enter.)

## Check yourself

1. A monitoring program connects to your server every minute, and reports "alive" if `connect` succeeds. What does it really test?

<details><summary>Answer</summary>That a listening socket exists. The program behind it may hang, and the kernel still says yes, until the queue is full. A good test asks a question and waits for the answer.</details>

2. `ss -tln` shows `LISTEN 5 64` for your port, and the 5 doesn't go away. What does that tell you?

<details><summary>Answer</summary>Five visitors are waiting, and the program doesn't take them out. It is busy, or stuck.</details>

3. The queue is full. Does the next visitor get "Connection refused"?

<details><summary>Answer</summary>No, no answer at all. Their <code>connect</code> goes on waiting, and their kernel asks again. "Refused" is an answer. Usually it means that nobody listens at this port and address, so look there with <code>ss -tln</code> first. If somebody does, ask for a firewall: it can send the same answer (module 06, lesson 10).</details>

## Recap

- After `listen` the kernel completes the calls by itself and lets them wait in a queue.
- The backlog asks for a length of the queue. It doesn't limit the number of conversations, and Linux lets in one more than you say.
- A successful `connect` proves that there is an open door. It doesn't prove that anybody is at the desk.

The bench is full, and your visitors are patient. It is time to call somebody in.
