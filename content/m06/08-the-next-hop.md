# The next hop

**Where we are.** The Pi compared network bits and found that the server is far away (lesson 6). So the packet goes to "the router". Until now that was a word. This lesson shows how the Pi knows which machine it is, and what exactly it hands over.

## A post office doesn't know the way

You bring a letter for Australia to the post office in your town. The people there don't know the street in Sydney. They know which bag goes to the airport. At the airport they know which plane goes in the right direction. Nobody on the way has the whole route in mind, and the letter arrives.

> **Key term — router:** a machine with interfaces in two or more networks, which passes packets on from one to the other. The one at home has one foot in your house and one in the network of your provider.

> **Key term — default gateway:** the router to which a machine gives everything that isn't for its own network.

## The Pi's list of directions

```text
$ ip route
default via 192.168.1.1 dev eth0
192.168.1.0/24 dev eth0 proto kernel scope link src 192.168.1.50
```

Read the second line first. "192.168.1.0/24 is on `eth0`": near, deliver directly. The first line covers the rest: "everything else goes **via** 192.168.1.1". This is the decision from lesson 6, as the kernel stores it. The list is called the **routing table**.

If several lines fit a target, the most precise one wins, and `default` is the least precise of all. Module 19 looks at that rule closely. Your Pi prints a few more words, such as `proto dhcp` and `metric 100`. Lesson 9 explains both.

## Two envelopes, two addressees

Now the layers from lesson 1 pay off. The packet is for the server. The frame is for the router:

```text
 frame    from  dc:a6:32:4b:07:1e   the Pi
          to    3c:84:6a:10:22:01   the ROUTER

   packet   from  192.168.1.50      the Pi
            to    203.0.113.10      the SERVER
```

So the Pi doesn't ask "who has 203.0.113.10?". Nobody in the room could answer. It asks for the router's MAC address, puts it on the outer envelope, and leaves the server's address on the inner one. The frame in lesson 1 shows it: its first six bytes are `3c 84 6a 10 22 01`, the router. The server, `cb 00 71 0a`, stands further inside.

You can check that afterwards. We pinged the server, and then looked into the neighbour table:

```text
$ ping -c 1 203.0.113.10
PING 203.0.113.10 (203.0.113.10) 56(84) bytes of data.
64 bytes from 203.0.113.10: icmp_seq=1 ttl=63 time=0.259 ms
$ ip neigh
192.168.1.23 dev eth0 lladdr a4:c3:f0:5d:88:21 REACHABLE
192.168.1.1 dev eth0 lladdr 3c:84:6a:10:22:01 REACHABLE
```

The Pi has talked to the server, and doesn't know its MAC address. It never will.

## See it in C++

Your programs will want to know whether a router is known at all. The kernel shows its routing table in `/proc/net/route`. These are the first four columns:

```text
Iface   Destination  Gateway   Flags
eth0    00000000     0101A8C0  0003
eth0    0001A8C0     00000000  0001
```

Where is 192.168.1.1? It is `0101A8C0`, and it reads backwards: `C0`, `A8`, `01`, `01` from the right. In lesson 4 we said that somebody does it differently. Here he is. The kernel keeps these four bytes in network order in memory: `C0 A8 01 01`. When it prints them, it treats them as *one number of this processor*. On the Pi, the first byte in memory is the lowest one (module 04, lesson 7), and so it ends up on the right.

`demos/default_route.cpp` reads the table:

```cpp
// Finds the router (the "default gateway") the way the kernel knows it: /proc/net/route.
#include <charconv>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>

// "0101A8C0" -> 0x0101A8C0. The whole text must be hex digits, otherwise there is no answer.
std::optional<std::uint32_t> parse_hex(std::string_view text) {
  std::uint32_t value = 0;
  const char* const end = text.data() + text.size();
  const auto [stopped_at, error] = std::from_chars(text.data(), end, value, 16);
  if (error != std::errc{} || stopped_at != end) return std::nullopt;
  return value;
}

// The kernel stores an address in network byte order, then prints those four bytes as if they
// were one number on this little-endian CPU. So the FIRST part of the address is the LOWEST byte.
std::string address_text(std::uint32_t raw) {
  return std::to_string(raw & 0xFF) + '.' + std::to_string(raw >> 8 & 0xFF) + '.' +
         std::to_string(raw >> 16 & 0xFF) + '.' + std::to_string(raw >> 24);
}

int main() {
  std::ifstream table("/proc/net/route");
  std::string line;
  std::getline(table, line);   // the first line holds the column titles

  bool found = false;
  while (std::getline(table, line)) {
    std::istringstream columns(line);
    std::string interface, destination, gateway;
    columns >> interface >> destination >> gateway;

    if (destination != "00000000") continue;   // 0.0.0.0 here means "everything else"
    const auto raw = parse_hex(gateway);
    if (!raw) continue;
    std::cout << "everything else goes to " << address_text(*raw) << " through " << interface
              << "   (file says " << gateway << ")\n";
    found = true;
  }
  if (!found) std::cout << "no router known: only the local network is reachable\n";
}
```

- `std::from_chars(…, value, 16)` reads hex: the last argument is the base. You used it with decimal numbers in module 01.
- `from_chars` returns a small struct with two fields, where it stopped and an error code. Until now you wrote `result.ptr` and `result.ec`. `const auto [stopped_at, error] = …` takes the struct apart and gives each field a name of its own. This is called a **structured binding**.
- The reader is strict, as in lesson 5: the whole text must be hex digits, or there is no answer.
- `address_text` takes the **lowest** byte first. For an address in host order that would be wrong. If you print an address and it comes out backwards, look here.
- The destination `00000000` is the default route.

> **Coming from C#:** A structured binding looks like `var (where, error) = …` for a tuple. It works with every simple struct, and the names go by the order of the fields, not by their own names. If you exchange the two, the compiler may not notice.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m06/default_route
everything else goes to 192.168.1.1 through eth0   (file says 0101A8C0)
```

Before the Pi had an address, the same program said:

```text
no router known: only the local network is reachable
```

> **Common mistake:** Reading "I know a router" as "the internet works". The table says where the Pi *would* send a packet. The router may be switched off, and its own cable may be out. To find out, you have to send something.

> **Pi 4B limit:** The Pi has two ways out, `eth0` and `wlan0`. If both are connected, the program prints two lines, because there are two default routes. Which one is used, and what happens when the better one breaks, is the next lesson.

> **On the bench:** Run `./build/m06/default_route`. Then ping the address that it prints, with `ping -c 3`. Then run `ping -c 3 1.1.1.1`, a public server that answers pings. If the first works and the second fails, the fault lies behind your router, and no change on your Pi will help. Remember this pair of commands. It saves hours.

## Check yourself

1. The Pi sends a packet to `203.0.113.10`. Whose MAC address stands in the frame, and whose IP address in the packet?

<details><summary>Answer</summary>The router's MAC address, and the server's IP address. The frame is for one hop, and the packet is for the whole way.</details>

2. On the Pi, `/proc/net/route` shows the gateway `FE01A8C0`. Which address is that?

<details><summary>Answer</summary>Read the bytes from the right: C0, A8, 01, FE. That is 192.168.1.254.</details>

3. Your Pi has a link and an address, but no default route. What still works?

<details><summary>Answer</summary>Everything in its own network: the laptop answers, and so does SSH from it. Anything outside fails at once, with "Network is unreachable", because the table has no line that fits.</details>

## Recap

- Far packets go to the default gateway. It stands in `ip route`, and in `/proc/net/route`.
- The frame carries the router's MAC address, the packet the server's IP address.
- `/proc/net/route` prints addresses backwards on the Pi.

You never typed any of this into your Pi: no address, no prefix, no gateway. Somebody told it, and can also take it back.
