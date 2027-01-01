# A minute of memory

**Where we are.** In lesson 3 there was a line in `door.hpp` that we asked you to believe for now. It is time to take it away and to see what it does for you. In this lesson a server stops, nothing is running any more, and its port is still taken. You find out by whom, and that there is a good reason for it.

## The last word

Two people end a phone call. "That was all, bye." – "Bye!" The first one has to make sure that this last "bye" was heard. If not, the other one will ask again: "Are you still there?" So the first one keeps the phone to their ear for a moment. Only then do they put it away.

TCP does the same. Remember the goodbye from module 06, lesson 11. Each side says "that was all from me", and each gets a "got it". The side that hangs up **first** says the last "got it", and it never finds out whether that one arrived. So its kernel keeps a note about the conversation for a while. Here a server on the Pi hangs up first, and the visitor is the laptop:

```text
 server       the Pi's              the laptop's
 program      kernel                kernel

 close()      "that was all"  --->
                              <---  "from me too"
              "got it"        --->  forgets at once
              writes the note
 ends         keeps the note
 (gone)       keeps the note
 (gone)       after 60 seconds:
              forgets
```

> **Key term — TIME_WAIT:** the state of a conversation that is over and not yet forgotten. Both sides have said goodbye, and the note lies with the one that hung up first. On Linux it lasts 60 seconds.

The note has two uses. If the last "got it" was lost, somebody is there to repeat it. And if an old packet of this conversation is still wandering about in the network, it can't be mistaken for a part of a new one with the same four numbers. After a minute no such packet is left.

The program has nothing to do with this. With `close` it has left the goodbye to the kernel. When it ends, the kernel goes on running, and the note is in the kernel's own list. We tried it with `who_can_knock` on the Pi and one call from the laptop. The server hung up, we pressed Ctrl-C, and then we looked on both machines:

```text
Pi:     $ pgrep who_can_knock
Pi:     $ ss -tan state time-wait
Recv-Q Send-Q Local Address:Port Peer Address:Port
0      0       192.168.1.50:5050 192.168.1.23:53406
laptop: $ ss -tan state time-wait
Recv-Q Send-Q Local Address:Port Peer Address:Port
```

`pgrep` finds no such program any more. The Pi's kernel has the note all the same, and the laptop's list is empty. If the laptop hangs up first, the two kernels change places. Then the laptop says the last "got it", and the note is in *its* list.

It takes a complete goodbye, though. As long as the other side hasn't hung up as well, the conversation isn't over, and the minute hasn't begun. And a line that was cut, as by the rude visitor in lesson 7, leaves no note at all.

## Why it hurts the server

The note says "192.168.1.50:5050 was talking to 192.168.1.23:53406". So port 5050 is still mentioned somewhere. And `bind` is careful: as long as such a note exists, it doesn't give the port to anybody.

If the **visitor** hangs up first, the note lies with them, with their ephemeral port. That bothers nobody. Next time the kernel picks another number. A server can't do that. Its number is the one thing that must not change.

And a server hangs up first more often than you think:

- It has answered and closes, as `visitor_book` does.
- It drops a visitor who is silent for too long.
- You press Ctrl-C while somebody is connected. The kernel closes all sockets of a program that ends.

## See it in C++

`demos/who_hangs_up.cpp` plays a short visit with both roles in one program. Then the "server" stops, and a new one wants the same port. It tries until it gets it, and measures the time:

```cpp
// Plays one short visit. Then the server stops, and a new one wants the same port.
//   who_hangs_up PORT server|visitor          who hangs up first?
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <exception>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>

#include "door.hpp"   // for parse_number
#include "nk/tcp.hpp"

// A door without any option. If the port is taken, the result is empty.
nk::UniqueFd plain_door(std::uint16_t port) {
  sockaddr_in mine{};
  mine.sin_family = AF_INET;
  mine.sin_port = htons(port);
  mine.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  nk::UniqueFd fd(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&mine), sizeof mine) != 0) {
    if (errno == EADDRINUSE) return nk::UniqueFd();
    nk::throw_errno("bind");
  }
  if (::listen(fd.get(), 64) != 0) nk::throw_errno("listen");
  return fd;
}

void one_visit(int door, std::uint16_t port, bool server_first) {
  nk::UniqueFd visitor = nk::tcp_connect("127.0.0.1", port);
  nk::UniqueFd conversation(::accept4(door, nullptr, nullptr, SOCK_CLOEXEC));
  if (!conversation) nk::throw_errno("accept");
  (server_first ? conversation : visitor).reset();
  std::this_thread::sleep_for(std::chrono::milliseconds(50));   // the goodbye arrives
  (server_first ? visitor : conversation).reset();
}

int main(int argc, char** argv) {
  const std::string first = argc == 3 ? argv[2] : "";
  if (first != "server" && first != "visitor") {
    std::cerr << "usage: who_hangs_up PORT server|visitor\n";
    return 2;
  }
  try {
    const auto port = static_cast<std::uint16_t>(parse_number(argv[1], 1, 65535));
    nk::UniqueFd door = plain_door(port);
    if (!door) {
      std::cout << "port " << port << " is still taken\n";
      return 1;
    }
    one_visit(door.get(), port, first == "server");
    door.reset();   // the server stops
    std::cout << "the " << first << " hung up first. Then the server stopped" << std::endl;

    const auto start = std::chrono::steady_clock::now();
    while (!(door = plain_door(port))) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const std::chrono::duration<double> waited = std::chrono::steady_clock::now() - start;
    std::cout << "a new server got port " << port << " after " << std::fixed << std::setprecision(1)
              << waited.count() << " seconds\n";
  } catch (const std::exception& problem) {
    std::cerr << "who_hangs_up: " << problem.what() << "\n";
    return 1;
  }
}
```

- `plain_door` is lesson 1 again, **without** the mysterious option. If the port is taken, it returns an empty `UniqueFd`, because here that is a result and not a fault.
- One program can play both sides because of lesson 3: `tcp_connect` succeeds before anybody has called `accept4`.
- `(server_first ? conversation : visitor).reset()` hangs up on one side. After 50 ms the other one follows.
- `while (!(door = plain_door(port)))` assigns and checks in one line. The loop ends as soon as there is a door.

## Run it

First the harmless case. Look for the note right afterwards, in window B:

```text
pi@sentinel:~/course/code $ ./build/m08/who_hangs_up 5061 visitor
the visitor hung up first. Then the server stopped
a new server got port 5061 after 0.0 seconds
```

```text
$ ss -tan state time-wait '( sport = :5061 or dport = :5061 )'
Recv-Q Send-Q Local Address:Port  Peer Address:Port
0      0          127.0.0.1:33032    127.0.0.1:5061
```

There is a note. But it lies at port 33032, the visitor's side. Port 5061 only appears as the partner.

Now the server hangs up first. **You need a little patience for this one:**

```text
pi@sentinel:~/course/code $ ./build/m08/who_hangs_up 5060 server
the server hung up first. Then the server stopped
a new server got port 5060 after 61.8 seconds
```

While it was waiting, `ss` showed the culprit. With `-o` you even see how much time is left:

```text
$ ss -tano state time-wait 'sport = :5060'
Recv-Q Send-Q Local Address:Port  Peer Address:Port
0      0          127.0.0.1:5060     127.0.0.1:50980 timer:(timewait,55sec,0)
```

The two runs differ in the order of two lines. One costs nothing, and the other costs a minute. (61.8 and not 60: the kernel clears its notes away in groups, and not to the second.)

And if you lose patience, press Ctrl-C and start it again:

```text
pi@sentinel:~/course/code $ ./build/m08/who_hangs_up 5064 server
the server hung up first. Then the server stopped
^C
pi@sentinel:~/course/code $ ./build/m08/who_hangs_up 5064 server
port 5064 is still taken
```

A new program, and the same answer. The note doesn't care which program is asking.

```visual
file: who-keeps-the-note.html
caption: The same goodbye twice. Choose who hangs up first, and see on which side the note stays, and which port is in it.
text: At the top is the visitor's kernel, below it the server's kernel, and at the bottom the server's program. The visitor has port 50980, the server port 5060. Each kernel shows its side of the conversation, and has a place for a note. You choose who hangs up first.
  Server first, step 1: the server's kernel says "that was all". Step 2: the visitor's kernel says "from me too".
  Step 3: the server's kernel says the last "got it". The visitor's kernel forgets the conversation at once. The server's kernel keeps a note: TIME_WAIT, own port 5060.
  Step 4: the old server has stopped, and a new one asks for port 5060. bind says "Address already in use", although no program has the port.
  Step 5: about a minute later the note is gone, and the same bind works.
  Visitor first, steps 1 to 3: the same three messages the other way round. Now the note lies in the visitor's kernel and says: own port 50980.
  Step 4: a new server asks for port 5060 and gets it at once. The note blocks only 50980, and nobody needs that number again.
  So the messages are the same, and only the side of the note is different. The picture is a simulation. It uses the ports of our second run for both cases.
```

> **Common mistake:** Looking for the program that has the port, finding none, and rebooting the Pi. That helps, because the notes lie in the kernel's memory, and a new kernel begins with an empty one. But it stops everything else on the Pi as well, and a minute of waiting does the same. `ss -tan` shows such notes with the state `TIME-WAIT`. No program name stands beside them, because no program owns them.

> **Pi 4B limit:** Your finished device restarts by itself after an update or a crash, and nobody stands beside it. If it can't have its port for a minute, it is dead for a minute, or gives up altogether. On your desk this is a nuisance. In a cupboard at the customer's it is a failure.

> **On the bench:** Look at the notes of your own SSH windows. Run `ss -tan state time-wait` on the Pi. Close one SSH window by typing `exit`, and run it again. Did a note appear, with which port, and so: who hung up first? (For the next lesson, open a new window, and type `cd ~/course/code` there.)

## Check yourself

1. A visitor sends `quit`. The server answers and closes, and then the visitor closes. On which side does the note lie?

<details><summary>Answer</summary>With the server. It closed first, although the visitor was the one who wanted to go.</details>

2. You could change the protocol so that the visitor always hangs up first. Would the problem be solved?

<details><summary>Answer</summary>Mostly, for polite visitors. But you still have to drop the silent ones, and Ctrl-C still closes everything. A server can't rely on the others to go first.</details>

3. Is a port with such a note lost for clients, too?

<details><summary>Answer</summary>It is one number out of 28,232. The kernel takes another one. Only somebody who insists on exactly this number notices.</details>

## Recap

- When both sides have hung up, the one that did it first keeps a note in its kernel, for 60 seconds.
- The note stays when the program ends, and it makes `bind` refuse the port.
- Servers often hang up first, and they are the ones who need the same number again.

Waiting for a minute is no solution, and changing the port is none either. There is an option for this, and it has a catch.
