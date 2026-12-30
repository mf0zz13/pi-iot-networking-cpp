# The way back

**Where we are.** The reading has reached the server (lessons 8 to 11). Now the server wants to answer, for example with "red on". The sender's address on the packet was 192.168.1.50. This last lesson shows why that address is useless on the internet, how an answer gets home all the same, and what follows from it for every device that you will build.

## Room 12

You are staying in a hotel, in room 12, and write letters. If you put "room 12" on the back as the sender, no answer will ever arrive. There is a room 12 in every hotel in the world.

So the reception helps. It puts the hotel's address on the envelope, and writes in a book: "letter number 7 was from room 12". When an answer to letter 7 comes, somebody looks into the book and brings it up.

What if a letter arrives that answers nothing, and says only "for the hotel"? The book has no entry. Nobody knows whose it is.

## Addresses that belong to nobody

Three ranges are reserved for use inside houses and companies. Everybody may use them, and routers on the internet don't carry them:

| Range | Often seen in |
|---|---|
| 10.0.0.0/8 | companies, some home routers |
| 172.16.0.0/12 | companies, virtual machines |
| 192.168.0.0/16 | most homes |

> **Key term — private address:** an address from these ranges. It is unique in your house only. Your router also has a **public** one, from your provider, and that one is unique in the world.

## The book at the reception

> **Key term — NAT:** Network Address Translation. The router replaces the private address of a packet that goes out with its own public one, and remembers that. For the answer, it does the same backwards.

The number of the letter is the **port**. That works because the port chooses one conversation on the sender's side (lesson 10).

What if two machines happen to use the same port? We tried it. The Pi and the laptop both send from port 40000 to the same server. This is a recording **inside** the house:

```text
IP 192.168.1.50.40000 > 203.0.113.10.9001: UDP, length 11
IP 192.168.1.23.40000 > 203.0.113.10.9001: UDP, length 6
```

And the same two packets **outside**, behind the router:

```text
IP 198.51.100.7.40000 > 203.0.113.10.9001: UDP, length 11
IP 198.51.100.7.23181 > 203.0.113.10.9001: UDP, length 6
```

The server sees two visitors with one address. The Pi came first and kept its port. 40000 was taken then, so the router gave the laptop's packet another one. Its book now says:

| Inside | Outside |
|---|---|
| 192.168.1.50:40000 | 198.51.100.7:40000 |
| 192.168.1.23:40000 | 198.51.100.7:23181 |

Now the server answers to 198.51.100.7:23181. The router finds that port in its book, and the laptop behind it. And a packet for a port that isn't in the book, such as 22, is thrown away: nobody in the house has asked for it.

```visual
file: routers-book.html
caption: Two packets out, one answer in, one stranger. Before step 6, look into the book yourself.
text: In your house stand the Pi and the laptop, on the internet a server and a stranger. Between them is the router with its book, which has two columns, inside and outside. Each packet is a card with its sender and its destination. There are seven steps.
  Step 1: the Pi's packet, from 192.168.1.50:40000 to 203.0.113.10:9001, reaches the router.
  Step 2: the router writes 198.51.100.7:40000 on it as the sender, notes in its book that this is 192.168.1.50:40000, and sends it to the server.
  Step 3: the laptop's packet reaches the router, from 192.168.1.23:40000, so from the same port.
  Step 4: outside, 40000 is taken. The router writes 198.51.100.7:23181 on it, notes that too, and sends it on.
  Step 5: the server answers, to 198.51.100.7:23181. It knows no other address.
  Step 6: the router finds 23181 in its book, writes 192.168.1.23:40000 on the packet as the destination, and the laptop gets its answer.
  Step 7: a stranger sends a packet to 198.51.100.7:22. The book has no entry for port 22, and the router throws it away.
  An entry appears when a packet goes out, and never when one comes in. The picture is a simulation. The addresses and ports of steps 1 to 4 are from the recording.
```

## See it in C++

`demos/nat_story.cpp` plays the book with a `std::map` from module 05. It is a simulation. No packet is sent:

```cpp
// Plays the table in a home router. No network needed: it only shows who gets through, and why.
#include <cstdint>
#include <iostream>
#include <map>
#include <string>

struct Endpoint {
  std::string ip;
  std::uint16_t port;
};

class HomeRouter {
 public:
  // A packet leaves the house. The table remembers who sent it.
  void out(const std::string& who, const Endpoint& inside) {
    std::uint16_t port = inside.port;            // keep the port if it is free ...
    while (table_.contains(port) && !same(table_.at(port), inside)) ++port;   // ... or take the next one
    table_[port] = inside;
    std::cout << "out  " << who << " " << inside.ip << ":" << inside.port << "  ->  leaves as " << public_ip_
              << ":" << port << "\n";
  }

  // A packet arrives from the internet for one of our public ports.
  void in(const std::string& who, std::uint16_t port) const {
    std::cout << "in   " << who << " to " << public_ip_ << ":" << port << "  ->  ";
    const auto found = table_.find(port);
    if (found == table_.end()) {
      std::cout << "no entry, thrown away\n";
    } else {
      std::cout << "goes to " << found->second.ip << ":" << found->second.port << "\n";
    }
  }

 private:
  static bool same(const Endpoint& a, const Endpoint& b) { return a.ip == b.ip && a.port == b.port; }

  std::string public_ip_ = "198.51.100.7";
  std::map<std::uint16_t, Endpoint> table_;   // public port -> who is behind it
};

int main() {
  HomeRouter router;
  router.in("the server", 40000);
  router.out("the Pi    ", {"192.168.1.50", 40000});
  router.out("the laptop", {"192.168.1.23", 40000});
  router.in("the server", 40000);
  router.in("the server", 40001);
  router.in("a stranger", 22);
}
```

- The key of the table is the **public** port, because that is what the router knows when an answer comes in.
- `out` keeps the port if it is free, and takes the next one otherwise. The router in our recording picked one at random. Both are fine, as long as the book is right.
- `in` uses `find`, and not `[]`. Looking for an entry must not create one.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m06/nat_story
in   the server to 198.51.100.7:40000  ->  no entry, thrown away
out  the Pi     192.168.1.50:40000  ->  leaves as 198.51.100.7:40000
out  the laptop 192.168.1.23:40000  ->  leaves as 198.51.100.7:40001
in   the server to 198.51.100.7:40000  ->  goes to 192.168.1.50:40000
in   the server to 198.51.100.7:40001  ->  goes to 192.168.1.23:40000
in   a stranger to 198.51.100.7:22  ->  no entry, thrown away
```

Compare the first line with the fourth. Same sender, same destination, and two outcomes. In between, the Pi has sent something. **An entry appears when a packet goes out, and never when one comes in.**

## Who has to call first?

That line decides how your device is built. The server can't start the conversation. In the practice network we let it try to reach the Pi:

```text
$ nc -v 198.51.100.7 9000
nc: connect to 198.51.100.7 port 9000 (tcp) failed: Connection refused
$ nc -v 192.168.1.50 9000
nc: connect to 192.168.1.50 port 9000 (tcp) failed: Network is unreachable
```

The first one knocked at the router itself, and nobody listens there. (Many home routers don't even answer.) For the second one, the server has no way at all to a private address. And the Pi was listening on port 9000 the whole time.

Then the other way round. The server waits with a command, and the Pi calls:

```text
$ echo hello from the Pi | nc 203.0.113.10 9002
red on
```

The command came in through the conversation that the Pi had opened. So the device calls the server, keeps the conversation open, and gets its commands through it. Yours will do exactly that in module 17.

> **Common mistake:** Planning a device that waits at home until somebody on the internet connects to it. It works on your desk, because there the laptop is in the same network. At the customer's, nobody gets through. (Routers offer "port forwarding" for this, a permanent entry in the book. Leave it off. You open a door to the whole world with it, and we never need it.)

NAT is no guard. It stops strangers because it doesn't know where to put them. It does nothing about a bad program that is already in the house and calls out.

> **Pi 4B limit:** The Pi has enough interfaces to be the reception itself: one foot in the cable, one in the Wi-Fi. In module 19 it becomes such a router, and you write its book.

> **On the bench:** Compare your two addresses. `ip -br addr` shows the private one. The public one you see on any "what is my IP" page, opened on a computer in the same house. All your devices show the same one there. Don't publish it.

## Check yourself

1. A friend sits in their own home and connects to `192.168.1.50` to reach your Pi. Where does the packet go?

<details><summary>Answer</summary>It stays in your friend's house. If their network uses the same range, it means a machine there, if there is one with this number.</details>

2. The laptop has sent a datagram to the server, and the router's book has an entry for it. The server now answers. What stands in the packet as the destination when it arrives at the router, and what when it leaves it?

<details><summary>Answer</summary>First the router's public address and the port from the book, 198.51.100.7:23181. Then the laptop's own, 192.168.1.23:40000.</details>

3. Why does the router look up the port, and not the address, when a packet comes in?

<details><summary>Answer</summary>The address is always the same: its own public one. Only the port tells the conversations apart.</details>

## Recap

- Private addresses are unique in one house only. The internet doesn't carry them.
- NAT writes the router's public address on outgoing packets, and finds the way back by the port.
- An entry appears only from inside. So the device calls, and the server answers.

You can now follow a reading all the way and back, and name the place where it can get stuck. In the tutorial the Pi checks the first of these places itself, and shows you the result on three LEDs.
