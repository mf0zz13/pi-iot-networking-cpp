# A copy of every frame

**Where we are.** In module 17 you wrote MQTT packets byte by byte and gave them to TCP. What TCP and the layers below add to them, you have not seen yet. In module 06 you opened one recorded frame like a set of envelopes. You knew how thick each envelope was, and you skipped what was written on it. In this module you read the writing. First we need fresh frames, straight from the Pi's own network interface, in our own C++ program.

## The mail room with a copying machine

So far the kernel has worked like a mail room. Frames arrive, the kernel opens the envelopes, checks them and throws them away. Your program receives only the letter inside. For almost every program that is right.

There is a second service. You can ask the mail room to put a **copy of every unopened envelope** on your desk. The real mail is still delivered as before. You hold nothing up and you change nothing.

> **Key term — packet socket:** a socket of the family `AF_PACKET`. Each `recv` returns one complete frame, beginning with the Ethernet header. `tcpdump` is built on the same thing.

```text
  cable or Wi-Fi
        |
        v
   [ frame ] ---- copy ----> packet socket --> your tap
        |
        v
   kernel: Ethernet, IP, TCP
        |
        v
   normal socket --> the program the data was meant for
```

A program that listens in this way is called a **sniffer**. On `eth0` you get copies of what comes in and of what goes out, if you ask for every kind of frame.

## Two places where copies are made

You tell the kernel which kind of frame you want. The choice also decides the **direction**, and that surprises nearly everybody. To see why, follow a frame through the kernel:

```text
 coming in
   cable --> [ALL list] --> [list for its type] --> IPv4 code
                 |                 |
           ETH_P_ALL taps    ETH_P_IP taps

 going out
   IPv4 code --> [ALL list] --> cable
                     |
               ETH_P_ALL taps
```

When a frame **comes in**, the kernel must find out who handles it. It reads the type and looks into a list: who has registered for IPv4? The kernel's own IPv4 code stands there. A packet socket for `ETH_P_IP` is entered beside it, as one more receiver, and gets its copy.

When a frame **goes out**, that question never comes up. The kernel has made the frame itself, and it is on its way to the cable. Nobody has to be found, so the lists by type are not consulted. Only the short list of taps that want everything, `ETH_P_ALL`, is served on both ways.

| Tap bound with | Comes in | Goes out |
|---|---|---|
| `ETH_P_ALL` | every frame | every frame |
| `ETH_P_IP` | IPv4 frames | **nothing** |

We counted it in the practice network. The laptop pinged the Pi three times, with one tap of each kind on the Pi's `eth0`:

| Tap | Requests, coming in | Replies, going out |
|---|---|---|
| `ETH_P_ALL` | 3 | 3 |
| `ETH_P_IP` | 3 | 0 |

A sniffer needs `ETH_P_ALL`, or it hears half of each conversation. That is what we use in this lesson. `sudo tcpdump icmp` shows both directions, because tcpdump asks for `ETH_P_ALL` as well and filters afterwards. In the tutorial we want only what comes in, and there `ETH_P_IP` is the right choice.

## Whose mail may you copy?

Before any code, the rule for this whole module.

> **Safety:** Capture only on your own machine, in your own network. Frames contain names, habits and sometimes passwords of the people who use that network. Recording other people's traffic without permission is a crime in many countries, even if it was easy and even if you only wanted to learn. At work, at school or in a café: ask the owner, in writing, or leave it. If other people live with you, tell them.

You also see less than you may expect. A switch sends each frame only to the connector where the addressee is. So your Pi sees its own traffic, plus what is sent to everybody: ARP questions, broadcasts, multicasts. That is enough for every exercise here.

## One key instead of all keys

Because copies are sensitive, the kernel does not give them to everyone. In module 06 you used `sudo tcpdump`. `sudo` starts a program as root, and root may do everything: read every file, stop every service, erase the card. Our program will read bytes that come from strangers. If a bug lets a stranger take it over, they own whatever it may do. So it should be allowed as little as possible.

Linux cuts the power of root into about forty separate permissions.

> **Key term — capability:** one single permission out of root's collection. `CAP_NET_RAW` allows raw and packet sockets, and little else.

You can attach a capability to a program file. `setcap` does that, and `getcap` shows it:

| | `sudo ./frame_tap` | `setcap cap_net_raw+ep` once |
|---|---|---|
| Runs as | root | you, user `pi` |
| May open a packet socket | yes | yes |
| May read `/etc/shadow` or erase the card | yes | no |
| Files it creates belong to | root | you |

In `cap_net_raw+ep`, the `p` says that the program may have this permission, and the `e` says that it is switched on from the start.

Three properties of this method will surprise you sooner or later:

1. **It belongs to one file.** Compile again, and the new file has no capability. Run `setcap` again.
2. **It does not work in `/tmp`.** On Raspberry Pi OS, `/tmp` normally has the option `nosuid`, which tells Linux to ignore such permissions there. `setcap` reports no error, and the program still says "Operation not permitted". Build in your home folder.
3. **It is ignored under a debugger.** `strace ./frame_tap` and `gdb` start the program without the capability. Otherwise you could take over a privileged program with a debugger. For debugging, use `sudo strace`.

## See it in C++

`demos/frame_tap.cpp` collects a few frames and shows the 14 bytes at the front of each:

```cpp
// Asks the kernel for copies of whole frames and shows the first 14 bytes of each one.
// Needs CAP_NET_RAW. For your own machine, on your own network.
#include <arpa/inet.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <sys/socket.h>

#include <charconv>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd open_tap(const std::string& interface) {
  const unsigned index = ::if_nametoindex(interface.c_str());
  if (index == 0) nk::throw_errno("interface '" + interface + "'");

  nk::UniqueFd fd(::socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC, 0));   // 0: deliver nothing yet
  if (!fd) nk::throw_errno("packet socket");

  sockaddr_ll where{};   // the "address" of a packet socket: which interface, which kind of frame
  where.sll_family = AF_PACKET;
  where.sll_protocol = htons(ETH_P_ALL);   // every kind
  where.sll_ifindex = static_cast<int>(index);
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&where), sizeof where) < 0) {
    nk::throw_errno("bind to " + interface);
  }
  return fd;
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: frame_tap INTERFACE [FRAMES]\n";
    return 2;
  }
  std::size_t wanted = 4;
  if (argc > 2) {
    const std::string_view text = argv[2];
    std::from_chars(text.data(), text.data() + text.size(), wanted);
  }

  try {
    const nk::UniqueFd tap = open_tap(argv[1]);
    nk::Bytes buffer(65536);
    std::vector<nk::Bytes> frames;
    while (frames.size() < wanted) {
      const ssize_t size = ::recv(tap.get(), buffer.data(), buffer.size(), 0);   // one frame per call
      if (size < 0) nk::throw_errno("recv");
      frames.emplace_back(buffer.begin(), buffer.begin() + size);
    }
    // Printed only now. Over SSH, every line we print travels in a frame, and we would record that too.
    for (const nk::Bytes& frame : frames) {
      std::cout << frame.size() << " bytes\n" << nk::hexdump(nk::ByteView(frame).first(14));
    }
  } catch (const std::exception& problem) {
    std::cerr << "frame_tap: " << problem.what() << "\n";
    return 1;
  }
}
```

The lines that matter:

- `if_nametoindex` turns `eth0` into a number. The kernel numbers its interfaces, and a packet socket wants the number. 0 means that there is no such interface.
- `socket(AF_PACKET, SOCK_RAW, 0)`. `SOCK_RAW` means "with the Ethernet header". The last argument chooses the kind of frame. We pass 0, which means none yet. If we asked for everything here, copies from **all** interfaces would pile up until `bind` picks one.
- `sockaddr_ll` is one more member of the `sockaddr` family from module 07. The `ll` stands for link layer. It holds no IP address and no port, because at this level neither exists yet.
- `htons(ETH_P_ALL)` asks for every kind of frame. The number must be in network byte order. Forget `htons`, and `bind` succeeds, but no frame ever arrives.
- `recv` returns one frame per call, like a datagram in module 10. The buffer has 65536 bytes, although a frame on the cable has at most 1514. The kernel may glue several TCP segments together before it hands them to us, to save work.
- We print only at the end. The comment in the code says why.

> **Common mistake:** Printing a line for each frame while you are logged in over SSH. The line travels to your laptop in a frame. The program sees that frame and prints a line about it, which travels in a frame. The screen never stops again. Collect first, or leave out port 22.

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m18-packets -B build/m18
pi@sentinel:~/course/code $ cmake --build build/m18 -j2
pi@sentinel:~/course/code $ cd build/m18
pi@sentinel:~/course/code/build/m18 $ ./frame_tap eth0
frame_tap: packet socket: Operation not permitted
pi@sentinel:~/course/code/build/m18 $ sudo setcap cap_net_raw+ep ./frame_tap
pi@sentinel:~/course/code/build/m18 $ getcap ./frame_tap
./frame_tap cap_net_raw=ep
```

If your Pi uses Wi-Fi, write `wlan0`. If the shell does not find `getcap`, use `/usr/sbin/getcap`; if `setcap` is missing, install the package `libcap2-bin`.

Now start `./frame_tap eth0` and ping the Pi once from your laptop. This run comes from the practice network of module 06, where the laptop had not spoken to the Pi yet:

```text
$ ./frame_tap eth0
42 bytes
0000  ff ff ff ff ff ff a4 c3  f0 5d 88 21 08 06        |.........].!..|
42 bytes
0000  a4 c3 f0 5d 88 21 dc a6  32 4b 07 1e 08 06        |...].!..2K....|
98 bytes
0000  dc a6 32 4b 07 1e a4 c3  f0 5d 88 21 08 00        |..2K.....].!..|
98 bytes
0000  a4 c3 f0 5d 88 21 dc a6  32 4b 07 1e 08 00        |...].!..2K....|
```

You have seen this scene in module 06, as text from `tcpdump`. Now read it from the bytes:

| Bytes | Field | In the first frame |
|---|---|---|
| 0 to 5 | **destination** MAC address | `ff:ff:ff:ff:ff:ff`, everybody |
| 6 to 11 | **source** MAC address | `a4:c3:f0:5d:88:21`, the laptop |
| 12 and 13 | type of the content | `0x0806`, ARP |

The destination comes first, so that a switch can decide where to send the frame while the rest is still arriving. Three types matter to us: `0x0806` is ARP, `0x0800` is IPv4 and `0x86dd` is IPv6.

So the four lines say: ARP question to all, ARP answer to the laptop, an IPv4 packet to the Pi, an IPv4 packet back. On your network the frames of your own SSH session will be among them.

> **Pi 4B limit:** The Pi has one Ethernet connector and one Wi-Fi radio, and a tap is bound to one of them. If your SSH session uses Wi-Fi and you listen on `eth0` without a cable, `frame_tap` waits for ever. `ip -br addr` shows which interface is up.

> **On the bench:** Nothing new to wire; keep the circuit connected. Run `./frame_tap lo` in one window and `ping -c 1 127.0.0.1` in another. Every frame appears twice, once on its way out and once on its way in, and all MAC addresses are zero. (On `lo`, whatever goes out comes straight back in. So a tap for `ETH_P_IP` sees each frame there once.)

## Check yourself

1. You compile `frame_tap` again after a small change. Now it says "Operation not permitted". Why?

<details><summary>Answer</summary>The capability was attached to the old file. The compiler wrote a new one, and that has none. Run <code>sudo setcap cap_net_raw+ep ./frame_tap</code> again.</details>

2. A frame begins with `a4 c3 f0 5d 88 21`. Is that the sender?

<details><summary>Answer</summary>No, the receiver. The destination is always first.</details>

3. You bind a tap to `eth0` with `ETH_P_IP`, and the Pi pings the laptop. What do you receive?

<details><summary>Answer</summary>Only the laptop's replies. The requests go out, and on the way out the kernel serves only taps for <code>ETH_P_ALL</code>.</details>

4. Does a slow sniffer slow down the other programs' network traffic?

<details><summary>Answer</summary>It does not hold up the frames: it gets copies. If it reads too slowly, its own buffer runs full and the kernel drops further copies. The real frames are delivered as usual.</details>

## Recap

- An `AF_PACKET` socket delivers copies of whole frames, one per `recv`, from one interface. `ETH_P_ALL` copies both directions, `ETH_P_IP` only what comes in.
- `CAP_NET_RAW` on one file is enough. Root is not needed, and `setcap` must be repeated after each build.
- An Ethernet header is destination, source and type: 6 + 6 + 2 bytes.

Behind the type `08 00` an IPv4 packet begins, and its first 20 bytes decide where it goes and how long it is.
