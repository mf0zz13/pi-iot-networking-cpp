# Tutorial: pocket_dns, a name server for your bench

You are going to build `pocket_dns`, a small DNS server. It knows one name, `sentinel.home.arpa`, and answers with an address of your choice. The LEDs show what it is doing:

| Part | Meaning |
|---|---|
| yellow (GPIO27) | a question is being handled |
| green (GPIO22) | the last question was about our name |
| red (GPIO17) | the last question was about a name we do not know |
| button (GPIO23) | while you hold it down, the server keeps silent |

Why a server, when the lab is a client? You need somebody to talk to. Your client must cope with silence, with "no such name" and with a malicious answer, and a real server gives you none of these on demand. Yours does, at the press of a button. You also get a strict examiner for free: `dig` checks every byte that you send.

You need the circuit from modules 03 and 05, unchanged, and about 35 minutes. Your user is in the `gpio` group, so no `sudo`. **Without the breadboard,** put `NK_SIM=1` in front of the command. The LEDs become lines of text, and the button counts as not pressed.

The ending `home.arpa` is set aside for home networks. No public server will ever claim a name in there.

## Step 1: Hear a question

**Goal:** receive what `dig` sends and look at it.

```text
$ mkdir -p ~/bench && cd ~/bench
$ nano pocket_dns.cpp
```

```cpp
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/udp.hpp"

using namespace std::chrono_literals;

int main(int argc, char** argv) {
  const std::string bind_address = argc > 1 ? argv[1] : "127.0.0.1";
  try {
    const nk::UniqueFd socket = nk::udp_bind(5300, bind_address);
    std::cout << "answering on " << bind_address << " port 5300" << std::endl;

    while (true) {
      const auto datagram = nk::udp_receive(socket.get(), 1s);
      if (!datagram) continue;
      const std::string who = datagram->from.to_string();
      // HANDLE
      std::cout << who << "\n" << nk::hexdump(datagram->data) << std::flush;
    }
  } catch (const std::system_error& error) {
    std::cerr << "pocket_dns: " << error.what() << "\n";
    return 1;
  }
}
```

**Run it** in one SSH window, and ask in a second one:

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -I ~/course/code/netkit/include \
    pocket_dns.cpp -o pocket_dns
$ ./pocket_dns
```

```text
$ dig @127.0.0.1 -p 5300 +noedns +tries=1 sentinel.home.arpa
```

**What you should see** in the first window (port and id will differ):

```text
answering on 127.0.0.1 port 5300
127.0.0.1:34467
0000  47 a6 01 20 00 01 00 00  00 00 00 00 08 73 65 6e  |G.. .........sen|
0010  74 69 6e 65 6c 04 68 6f  6d 65 04 61 72 70 61 00  |tinel.home.arpa.|
0020  00 01 00 01                                       |....|
```

**Why.** The real DNS port is 53. Ports below 1024 need administrator rights, and a program that you are still testing should not have those. 5300 is free. Do not take 5353: other software on the Pi uses it for the `.local` names.

`dig` waits five seconds and gives up, because we do not answer yet. Find the four labels in the dump: 8, 4, 4 and the final 0.

## Step 2: Understand the question

**Goal:** turn the bytes into a name and a type, and refuse nonsense.

Put this above `main`:

```cpp
struct Question {
  std::uint16_t id;
  std::uint16_t flags;
  std::string name;
  std::uint16_t type;
  nk::Bytes raw;   // the question exactly as it arrived, to send it back
};

Question read_question(nk::ByteView message) {
  nk::ByteReader in(message);
  Question question{};
  question.id = in.u16();
  question.flags = in.u16();
  if ((question.flags & 0x8000) != 0) throw nk::ParseError("an answer, not a question");
  if (in.u16() != 1) throw nk::ParseError("not exactly one question");
  in.bytes(6);   // the other three counts

  const std::size_t start = in.position();
  while (const std::uint8_t length = in.u8()) {
    if (length > 63) throw nk::ParseError("bad label");
    if (!question.name.empty()) question.name += '.';
    for (const std::uint8_t c : in.bytes(length)) {
      question.name += c > 0x20 && c < 0x7F ? static_cast<char>(c) : '?';
    }
  }
  question.type = in.u16();
  in.u16();   // class
  const nk::ByteView raw = message.subspan(start, in.position() - start);
  question.raw.assign(raw.begin(), raw.end());
  return question;
}
```

In `main`, replace the line `// HANDLE` and the `std::cout` line below it:

```cpp
      try {
        const Question question = read_question(datagram->data);
        std::cout << who << ": " << question.name << " type " << question.type << std::endl;
        // REPLY
      } catch (const nk::ParseError& error) {
        std::cout << who << ": ignored (" << error.what() << ")" << std::endl;
      }
```

**Run it.** Compile, start, and send three things: a `dig` as before, a `dig` with `AAAA` at the end, and some rubbish (`-q0` ends `nc` right after the text has been sent, as in module 06):

```text
$ echo hello | nc -u -q0 127.0.0.1 5300
```

```text
answering on 127.0.0.1 port 5300
127.0.0.1:36076: sentinel.home.arpa type 1
127.0.0.1:47186: sentinel.home.arpa type 28
127.0.0.1:54680: ignored (not exactly one question)
```

**Why.**

- **A question that is an answer is refused.** Without this check, two servers that send each other an answer could keep on answering for ever.
- **Pointers are refused.** A question holds one name, so there is nothing to point back to. `length > 63` catches a pointer too, because its first byte is at least `0xC0`. In an answer you cannot do this. That is part of the lab.
- **The `try` stands inside the loop.** One bad datagram costs one line in the log, and the server lives on.
- `while (const std::uint8_t length = in.u8())` reads a length and stops at 0.

## Step 3: Answer

**Goal:** `dig` shows an address.

Add `#include "nk/ipv4.hpp"`, and this above `main`:

```cpp
constexpr std::uint16_t type_a = 1;

nk::ByteWriter start_reply(const Question& question, std::uint16_t rcode, std::uint16_t answers) {
  // 0x8000: this is an answer. 0x0400: we are the authority for this name.
  // 0x0100 (recursion desired) is copied from the question.
  const auto flags = static_cast<std::uint16_t>(0x8400 | (question.flags & 0x0100) | rcode);
  nk::ByteWriter out;
  out.u16(question.id).u16(flags).u16(1).u16(answers).u16(0).u16(0).bytes(question.raw);
  return out;
}
```

At the start of `main`, below `bind_address`:

```cpp
  const auto answer = nk::Ipv4Addr::parse(argc > 2 ? argv[2] : "192.168.1.50");
  if (argc > 3 || !answer) {
    std::cerr << "usage: pocket_dns [BIND_ADDRESS [ANSWER_ADDRESS]]\n";
    return 2;
  }
```

And in place of `// REPLY`:

```cpp
        const bool known = question.name == "sentinel.home.arpa";
        nk::ByteWriter reply;
        if (known && question.type == type_a) {
          reply = start_reply(question, 0, 1);
          // One record: the name (a pointer to offset 12), type, class, TTL, length, data.
          reply.u16(0xC00C).u16(type_a).u16(1).u32(30).u16(4).u32(answer->value);
        } else {
          // 0 = "the name exists, but has nothing of this type", 3 = "there is no such name"
          reply = start_reply(question, known ? 0 : 3, 0);
        }
        nk::udp_send(socket.get(), datagram->from, reply.view());
```

**Run it,** and ask again:

```text
$ dig @127.0.0.1 -p 5300 +noedns sentinel.home.arpa
;; Got answer:
;; ->>HEADER<<- opcode: QUERY, status: NOERROR, id: 41391
;; flags: qr aa rd; QUERY: 1, ANSWER: 1, AUTHORITY: 0, ...
;; WARNING: recursion requested but not available

;; QUESTION SECTION:
;sentinel.home.arpa.   IN  A

;; ANSWER SECTION:
sentinel.home.arpa.  30  IN  A  192.168.1.50

;; SERVER: 127.0.0.1#5300(127.0.0.1) (UDP)
;; MSG SIZE  rcvd: 52
```

(The output is shortened.) Ask for `printer.home.arpa` as well. The status is now `NXDOMAIN`, which is what `dig` calls rcode 3. Then ask for `sentinel.home.arpa AAAA`: status `NOERROR` and `ANSWER: 0`.

**Why.** You have used a compression pointer yourself. In every reply of ours the question starts at offset 12, so `0xC00C` always fits. The question is sent back as raw bytes. That way it is the same in every bit, and the client's check succeeds.

The warning is honest. `dig` wanted us to search for it, and we do not set RA, because we only know our own name. The TTL is 30 seconds. On a bench, addresses change, and nobody should keep an old one for long.

The two kinds of "no" differ for good reason. If you answer rcode 3 to the AAAA question, some clients conclude that the whole name does not exist, and do not use the A record either.

## Step 4: Light it up

**Goal:** see each question on the breadboard.

`open_bench()` from module 05 gives you the lamps and the button, ready to use. You need two calls from module 03: `set(true)` switches a lamp on, and in step 5 `pressed()` tells whether the button is down at this moment.

Add two includes:

```cpp
#include <thread>  // only for std::this_thread::sleep_for

#include "nk/bench.hpp"
```

As the first line inside the outer `try`:

```cpp
    nk::Bench bench = nk::open_bench();
```

Directly before `const bool known`:

```cpp
        bench.yellow->set(true);
```

And directly after `nk::udp_send(…)`:

```cpp
        bench.green->set(known);
        bench.red->set(!known);
        std::this_thread::sleep_for(100ms);   // long enough for the eye
        bench.yellow->set(false);
```

**Run it** and ask for a known and an unknown name. With `NK_SIM=1` you see:

```text
127.0.0.1:36168: sentinel.home.arpa type 1
[yellow] ON
[green] ON
[yellow] off
127.0.0.1:58142: printer.home.arpa type 1
[yellow] ON
[green] off
[red] ON
[yellow] off
```

**Why.** The reply goes out **before** the pause. The client gets its answer at once, and only the lamp takes its time. While we sleep, further questions wait in the socket's buffer in the kernel. For one bench that is fine. At ten questions per second, the lamp would set the pace of the server.

> **On the bench:** Give the server to your whole network. Find the Pi's address with `ip -br addr` and start `./pocket_dns 192.168.1.50 192.168.1.50`, with your address twice: where to listen, and what to answer. On your laptop, run `dig @192.168.1.50 -p 5300 sentinel.home.arpa`, or `nslookup -port=5300 sentinel.home.arpa 192.168.1.50` on Windows.

> **Safety:** Run this only in your own network, and do not forward the port in your router. DNS servers that answer the whole internet are misused to flood others with replies to forged questions.

## Step 5: The button that causes an outage

**Goal:** simulate a dead server without pulling a cable.

Directly below the line `const std::string who = …`:

```cpp
      if (bench.button->pressed()) {
        std::cout << who << ": keeping silent" << std::endl;
        continue;
      }
```

**Run it.** Hold the button down and ask. Expected on the Pi:

```text
$ dig @127.0.0.1 -p 5300 +noedns +tries=1 +time=2 sentinel.home.arpa
;; communications error to 127.0.0.1#5300: timed out
```

The server prints `127.0.0.1:43127: keeping silent`. Let go, ask again, and the answer is there.

**Why.** We read the question and throw it away. If we left it in the socket instead, it would be answered as soon as you let go. From outside, a lost datagram and a silent server look the same, and that is what we want to imitate.

## Step 6: A trap for your own client

**Goal:** a name whose answer contains a pointer that leads to itself.

Below the line with `known`:

```cpp
        const bool trap = question.name == "trap.home.arpa";
```

Between the `if` and the `else` of the reply:

```cpp
        } else if (trap) {
          reply = start_reply(question, 0, 1);
          const auto here = static_cast<std::uint16_t>(reply.size());
          reply.u16(static_cast<std::uint16_t>(0xC000 | here));   // a pointer to itself
          reply.u16(type_a).u16(1).u32(30).u16(4).u32(answer->value);
        } else {
```

And the red LED should not count the trap as unknown. It is not our own name either, so after a trap **both** lamps are dark:

```cpp
        bench.red->set(!known && !trap);
```

**Run it:**

```text
$ dig @127.0.0.1 -p 5300 +noedns trap.home.arpa
;; Got bad packet: bad compression pointer
48 bytes
d7 6f 85 00 00 01 00 01 00 00 00 00 04 74 72 61
70 04 68 6f 6d 65 04 61 72 70 61 00 00 01 00 01
c0 20 00 01 00 01 00 00 00 1e 00 04 c0 a8 01 32
```

**Why.** `reply.size()` before the write is the offset at which the next byte will stand: 32, or `0x20`. The first two bytes of the last line are `c0 20`: a pointer at 32 that leads to 32. `dig` refuses it, and so must your client.

> **Pi 4B limit:** Our server allows itself one core, one thread and one small answer per question. That is plenty for a house. It is no plan for a public server, where thousands ask at once. Part 3 of the course deals with many clients at the same time.

## What you built

A DNS server that `dig` accepts, with two kinds of "no", an outage button and a trap. The finished version is in `m11-dns/tutorial/pocket_dns.cpp`. Keep yours running: in the lab it is the partner for your client.
