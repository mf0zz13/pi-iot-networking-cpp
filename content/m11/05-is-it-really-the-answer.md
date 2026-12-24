# Is it really the answer? Trust, time and tries

**Where we are.** You can build a question (lesson 2) and read an answer without falling into a trap (lessons 3 and 4). In module 10 you sent datagrams with `udp_send` and waited with `udp_receive`. You learned there that anybody can send a datagram to your port, that datagrams get lost, and that an id ties an answer to its question. There, the id sorted out **late** answers. Now it also has to stop **false** ones. A false address would send your device to the wrong server.

## A letter with a return address

You write to a company and wait. A letter arrives. The return address on the envelope is right. Is it from them? Anyone can write a return address on an envelope. So you put a reference number into your letter, one that nobody can guess, and you accept only a reply that repeats it.

UDP is that envelope. With TCP, both sides first exchange three packets, so a stranger who cannot see the replies has a hard time joining in. With UDP, one datagram is enough, and its sender address can be forged.

An attacker who sits elsewhere does not see your question. But they can guess that you will soon ask for `www.example.com`, and send false answers in advance. If one of them fits and arrives before the real one, your program believes it.

## Three checks and a clock

| Check | Compare | Stops |
|---|---|---|
| sender | address **and** port with those we asked | strangers, stray packets |
| id | the first two bytes | blind guesses: 1 chance in 65536 for each try |
| question | name, type and class with ours | late answers to an earlier question |

What fails a check is ignored. It is not an error, because the real answer may still be on its way.

**The id must be unpredictable.** `ask_again` in module 10 numbered its questions 1, 2, 3. That sorts late answers, but everybody can guess it. So take the id from `std::random_device`, which gave your doorbell its session number: the kernel supplies a number that nobody can predict. The kernel also gives our socket a source port that is hard to guess, because we never bind it to a fixed one. The attacker has to hit both.

**Compare the question without regard to case.** In DNS, `Example.com` and `example.com` are the same name, and a server may send back a different mixture of upper and lower case. Only the letters `A` to `Z` count as equal to `a` to `z`. All other bytes must match exactly.

The standard library helps with such comparisons. `std::equal`, from `<algorithm>`, compares two ranges. You give it the start and end of the first and the start of the second. If you add a function as a fourth argument, that function decides whether two elements count as equal. For example, two rows of temperatures that may differ by up to one degree:

```cpp
const auto close = [](int a, int b) {
  return a - b <= 1 && b - a <= 1;
};
const bool same_day =
    std::equal(monday.begin(), monday.end(), tuesday.begin(), close);
```

It has no way to know where the second range ends. If `tuesday` is shorter than `monday`, it reads past the end. So compare the sizes first.

**Set an end time, not a waiting time.** You know this rule from module 10, lesson 4, and you used it in `find_devices`. Here the loop has a second way out, because the first right answer is enough:

```cpp
const auto deadline = Clock::now() + timeout;
while (Clock::now() < deadline) {
  const auto left = std::chrono::ceil<std::chrono::milliseconds>(
      deadline - Clock::now());
  const auto reply = udp_receive(fd, left);
  if (!reply) break;   // the time is over
  // not from our server, or not our question? continue;
  // otherwise this is it: read it and return
}
// here: nobody answered in time
```

Two mistakes look alike. With `while (true)` and the full 2 seconds in every `udp_receive`, one junk datagram per second keeps you waiting for ever. With the condition in the `while` line, but still the full 2 seconds in the call, a junk datagram after 1.9 seconds starts a last wait of 2 seconds: 3.9 in total. The end time has to be in both places. `Clock` is `steady_clock`, as before.

## No answer, bad answer, answer "no"

A lookup can end in four ways, and a device should treat them differently:

| What happened | In our library | Sensible reaction |
|---|---|---|
| answer with records | `DnsResponse`, `rcode` 0 | use it |
| "no such name" | `DnsResponse`, `rcode` 3 | do not repeat: the answer will be the same |
| nothing in time | `std::nullopt` | ask again, a few times: UDP loses datagrams |
| damaged answer | `ParseError` | report it; try again if you like |

There is also "the name exists, but has nothing of this type": `rcode` 0 with zero records. Many names have no AAAA record, for example. And if the flag TC is set, the answer did not fit into the datagram. Then the records may be incomplete, and `truncated` tells the caller. Clients can fetch the full answer over TCP. We leave that out: a single address nearly always fits.

> **Pi 4B limit:** Our bench has one thread, one button and three LEDs. While a lookup waits, the program does nothing else, and the button does not react. That is why `dns_lookup` insists on a timeout, and why the programs in this module keep it at 1 or 2 seconds. Module 13 shows how one thread can wait for many things at once.

## See it in C++

`demos/who_sent_this.cpp` contains all three parties: a client, a server and a stranger, each with its own socket on this machine. Nothing leaves the Pi. The kernel keeps datagrams until they are read, so one program can play all parts in turn.

```cpp
// Three datagrams claim to be the answer to one question. Only one of them is.
// Client, server and stranger are three sockets of this one program, all on 127.0.0.1.
#include <algorithm>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <random>
#include <string>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/tcp_server.hpp"   // local_port()
#include "nk/udp.hpp"

using namespace std::chrono_literals;

nk::SocketAddress address_of(const nk::UniqueFd& socket) {
  return nk::resolve("127.0.0.1", nk::local_port(socket.get()), SOCK_DGRAM).front();
}

// The question "pi.example A?" behind a header with this id.
nk::Bytes make_query(std::uint16_t id) {
  nk::ByteWriter out;
  out.u16(id).u16(0x0100).u16(1).u16(0).u16(0).u16(0);
  out.u8(2).text("pi").u8(7).text("example").u8(0).u16(1).u16(1);
  return out.take();
}

// The query again, turned into an answer: other flags, and one A record at the end.
nk::Bytes make_answer(nk::ByteView query, std::uint32_t address) {
  nk::ByteWriter out;
  out.bytes(query.first(2)).u16(0x8180).u16(1).u16(1).u16(0).u16(0);
  out.bytes(query.subspan(12));
  out.u16(0xC00C).u16(1).u16(1).u32(60).u16(4).u32(address);
  return out.take();
}

std::string verdict(nk::ByteView query, const nk::SocketAddress& asked, const nk::Datagram& reply) {
  if (reply.from.to_string() != asked.to_string()) return "refused: not from the server we asked";
  if (reply.data.size() < query.size()) return "refused: too short";
  if (!std::equal(query.begin(), query.begin() + 2, reply.data.begin())) return "refused: wrong id";
  if (!std::equal(query.begin() + 12, query.end(), reply.data.begin() + 12)) {
    return "refused: answers another question";
  }
  return "accepted";
}

int main() {
  const nk::UniqueFd server = nk::udp_bind(0);
  const nk::UniqueFd stranger = nk::udp_bind(0);
  const nk::UniqueFd client = nk::udp_socket();

  std::random_device random;   // numbers that nobody can predict, from the kernel
  const nk::Bytes query = make_query(static_cast<std::uint16_t>(random()));
  nk::udp_send(client.get(), address_of(server), query);

  // The server receives the question. The address it came from is where answers must go.
  const auto received = nk::udp_receive(server.get(), 1s);
  if (!received) return 1;
  const nk::Bytes honest = make_answer(received->data, 0xC0A80132);   // 192.168.1.50
  const nk::Bytes evil = make_answer(received->data, 0x06060606);     // 6.6.6.6
  nk::Bytes guessed = evil;
  guessed[0] ^= 0xFF;                                                 // the id is not ours

  nk::udp_send(stranger.get(), received->from, evil);    // knows the id, wrong sender
  nk::udp_send(server.get(), received->from, guessed);   // right sender, wrong id
  nk::udp_send(server.get(), received->from, honest);

  while (const auto reply = nk::udp_receive(client.get(), 200ms)) {
    const nk::ByteView data = reply->data;
    const std::uint32_t value = nk::ByteReader(data.last(4)).u32();
    std::cout << std::left << std::setw(13) << nk::Ipv4Addr{value}.to_string()
              << verdict(query, address_of(server), *reply) << "\n";
  }
  std::cout << "nothing more within 200 ms\n";
}
```

- `make_answer` shows how little an answer is: the id and the question copied, other flags, one record of 16 bytes behind them.
- The client was never bound to a port. It got one at the first send, and `received->from` tells the server which.
- `verdict` checks the length before it touches a byte. Without that, a datagram of one byte would make us read past the end.
- `std::equal` is used twice, without a fourth argument: here the bytes must be exactly the same. In the lab you add the rule for upper and lower case.
- The second forgery really comes from the server's socket. It stands for an attacker who forges the sender's address. Only the id gives it away.
- The first forgery has the right id, because our stranger is in the same program and can see it. Only the sender gives it away. No single check would have caught both.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m11/who_sent_this
6.6.6.6      refused: not from the server we asked
6.6.6.6      refused: wrong id
192.168.1.50 accepted
nothing more within 200 ms
```

> **On the bench:** `dig` makes the same checks. Send it a stranger's answer: run `nc -u -l 127.0.0.1 5320` in one window and `dig @127.0.0.1 -p 5320 +noedns example.com` in another. Within five seconds, type a few letters into the `nc` window and press Enter. `dig` prints `;; Warning: short (< header size) message received` and goes on waiting.

> **Safety:** These checks stop blind attackers. Somebody who sits **on the path**, such as the owner of a public Wi-Fi network, sees your question with its id and can forge a perfect answer. Plain DNS has no protection against that. So never treat "the name led me there" as proof that you are talking to the right server. The proof comes in module 16.

> **Common mistake:** Returning `nullopt` as soon as one datagram fails a check. Then anybody can switch off your lookups by sending you one byte.

## Check yourself

1. Why does a check of the id alone not suffice?

<details><summary>Answer</summary>There are only 65536 ids. An attacker can send thousands of guesses. The sender's address, our random port and the question must fit as well.</details>

2. You ask for name A, give up, and ask for name B from the same socket. The answer for A arrives now. Which checks catch it?

<details><summary>Answer</summary>The question does not fit, and the id does not either if you chose a new one. The sender is right this time. <code>dns_lookup</code> also uses a new socket for every call, so it would not even see it.</details>

3. `dns_lookup` returns a response with `rcode` 3. Should you try again?

<details><summary>Answer</summary>No. Somebody has answered, and the answer is that the name does not exist. Only silence is a reason to ask again.</details>

## Recap

- Accept an answer only if sender, id and question fit. Ignore everything else and keep waiting.
- Fix the end time once, on the monotonic clock.
- Silence, "no such name" and a damaged answer are different results, so our library reports them differently.

You have all the parts. In the tutorial you change sides: you build the server that answers.
