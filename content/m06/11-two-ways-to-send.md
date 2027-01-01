# Two ways to send

**Where we are.** In lesson 10 a reading travelled from one `nc` to another. You saw that it arrived, because you sat at both ends. A device sits at one end only. Whether it learns that its reading got lost depends on a choice that you make for it. This lesson shows the two ways to send, and what each one costs.

## A phone call and a postcard

On the phone you first make sure that somebody is there. You talk, the other one says "mhm", and if a word gets lost, you repeat it. In the end you both say goodbye.

A postcard you write, throw into the box, and forget. It arrives, or it doesn't. Nobody tells you.

> **Key term — TCP:** the phone call. Both sides agree to talk before any data travels. The receiver confirms what has arrived, lost pieces are sent again, and everything comes out in the order in which it went in.

> **Key term — UDP:** the postcard. One packet, called a **datagram**, goes out. Nobody agreed to it, and nobody confirms it.

| | TCP | UDP |
|---|---|---|
| Before the first byte | an agreement | nothing |
| Lost data | is sent again, by itself | is gone |
| Order | stays | may change |
| Nobody is listening | the sender gets an error | the sender may never notice |
| Header | 20 bytes or more | 8 bytes |
| Good for | commands, files, web pages | finding each other, DNS, live sound |

Both use ports, and each has its own set. TCP port 9000 and UDP port 9000 are two different doors.

## Count the frames of a phone call

Open three SSH windows to the Pi. In the first, `nc -l 9000`. In the second, a recording. If a machine talks to itself, the frames go through `lo`, also when you use its own address:

```text
$ sudo tcpdump -n -q -t -i lo port 9000
```

`-q` keeps the lines short. In the third window, send:

```text
$ echo temp=21.50 | nc -N 192.168.1.50 9000
```

This is the whole recording:

```text
IP 192.168.1.50.38746 > 192.168.1.50.9000: tcp 0
IP 192.168.1.50.9000 > 192.168.1.50.38746: tcp 0
IP 192.168.1.50.38746 > 192.168.1.50.9000: tcp 0
IP 192.168.1.50.38746 > 192.168.1.50.9000: tcp 11
IP 192.168.1.50.9000 > 192.168.1.50.38746: tcp 0
IP 192.168.1.50.38746 > 192.168.1.50.9000: tcp 0
IP 192.168.1.50.9000 > 192.168.1.50.38746: tcp 0
IP 192.168.1.50.38746 > 192.168.1.50.9000: tcp 0
```

tcpdump writes the port behind the address with a dot. 38746 is the port that the kernel picked for the sender. The number behind `tcp` counts the bytes of your data. A `tcp 0` alone doesn't say what the frame is for. So we recorded a second conversation without `-q`. Then tcpdump prints letters for the job of each frame, such as `Flags [S]`. (Module 18 reads them out of the bytes.)

| Line | Sent by | Flags | Means |
|---|---|---|---|
| 1, 2, 3 | sender, listener, sender | `[S]`, `[S.]`, `[.]` | "Can we talk?" – "Yes, can we?" – "Yes" |
| 4 | sender | `[P.]` | the reading |
| 5 | listener | `[.]` | "got it" |
| 6 | sender | `[F.]` | "that was all from me" |
| 7 | listener | `[F.]` | "got it, and from me too" |
| 8 | sender | `[.]` | "got it" |

Eight frames, and one of them carries data. The first three are the **three-way handshake**. Eight is what we counted, and no law: TCP may put a "got it" and a goodbye into one frame or into two, and it repeats what gets lost. If you count one more or one less, look at what each frame says.

## And of a postcard

Listen with `nc -u -l 9000`, and record as before. `-u` chooses UDP. There is no "hang up" in UDP, so tell `nc` to end when its input ends, with `-q0`:

```text
$ echo temp=21.50 | nc -u -q0 192.168.1.50 9000
```

This is the whole recording:

```text
IP 192.168.1.50.33703 > 192.168.1.50.9000: UDP, length 11
```

One frame, and the listener prints `temp=21.50`. Now stop the listener with Ctrl-C, and send again. `nc` says nothing, and ends with exit code 0, "all went well". Nobody has received the reading, and nobody told the sender. That is UDP. So ask on the receiving machine whether somebody waits: `ss -uln`, with `-u` for UDP. `ss -tln` and a knock with `nc -v` ask only about TCP.

And if a frame gets lost on the way? In the practice network the Pi sent to the laptop, and we let the frame with the reading disappear once. UDP: one frame, exit code 0, and the laptop had nothing. TCP: no "got it" came back, so the Pi sent the reading a second time after 0.2 seconds, by itself. The laptop got it, and nobody had to do anything. Nine frames in place of eight. (We kept the input of `nc` open for two more seconds, so that the goodbye came after the repair.)

The picture shows both cases, and also counts the bytes of the frames. For the case without a loss, the program below adds them up, too.

```visual
file: call-and-postcard.html
caption: Watch what the Pi can know. Then let the reading get lost.
text: Two lanes stand side by side, TCP and UDP. In both the Pi sends temp=21.50 to the laptop. Fields show what the Pi knows, what the laptop has, and how many frames and bytes have travelled. You choose whether the frame with the reading gets lost.
  Nothing gets lost, UDP: the reading arrives with the first frame, 53 bytes. The Pi knows only "sent".
  Nothing gets lost, TCP, eight steps: "Can we talk?", "Yes, can we?", "Yes", then the reading, "got it" from the laptop, "that was all from me", "got it, and from me too", and a last "got it". Eight frames, 555 bytes, and only the fourth carries the reading. After the fifth the Pi knows that it has arrived.
  The reading gets lost, UDP: the only frame disappears on the way. The laptop has nothing, and the Pi still knows only "sent". For the Pi this looks exactly as before.
  The reading gets lost, TCP: the fourth frame disappears, and no "got it" comes. After 0.2 seconds the Pi sends the reading again. This time the laptop confirms it, and the goodbye follows. Nine frames, 632 bytes, and the reading has arrived.
  The picture is a simulation, with the frames and sizes of our recordings.
```

> **Common mistake:** Leaving `nc -u -l` running, and sending twice. The second reading doesn't show up. The listening `nc` ties itself to its first sender, address *and* port, and every new `nc` sends from a new port. (From then on `ss -uln` doesn't list it any more.) The recording shows both datagrams, so the network is fine. Start the listener again before each test. In module 10 you write one that hears everybody.

## See it in C++

What does the choice cost? In the practice network we recorded the same reading between the Pi and the laptop with the size of each frame. `demos/envelope_cost.cpp` adds them up:

```cpp
// What does a reading of 11 bytes cost on the wire? The frame sizes come from a recording.
//   envelope_cost [READINGS PER DAY]     without an argument: one per minute
#include <charconv>
#include <iomanip>
#include <iostream>
#include <string_view>
#include <vector>

struct Way {
  std::string_view name;
  std::vector<int> frames;   // the size of each frame, in bytes, for one reading
};

int main(int argc, char** argv) {
  int per_day = 24 * 60;
  if (argc > 1) {
    const std::string_view text = argv[1];
    const auto result = std::from_chars(text.data(), text.data() + text.size(), per_day);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() || per_day < 1) {
      std::cerr << "usage: envelope_cost [READINGS PER DAY]\n";
      return 2;
    }
  }

  const std::vector<Way> ways{
      {"TCP, a new conversation each", {74, 74, 66, 77, 66, 66, 66, 66}},
      {"TCP, one that stays open", {77, 66}},
      {"UDP", {53}},
  };
  std::cout << "one reading: 11 bytes          frames  bytes   KB per day\n";
  for (const Way& way : ways) {
    int bytes = 0;
    for (const int size : way.frames) bytes += size;
    std::cout << std::left << std::setw(31) << way.name << std::right << std::setw(6) << way.frames.size()
              << std::setw(7) << bytes << std::setw(13) << std::fixed << std::setprecision(1)
              << static_cast<double>(bytes) * per_day / 1000 << "\n";
  }
}
```

- `Way` keeps a name and a list of frame sizes. The first list is the phone call from above, on the way to the laptop: 74, 74 and 66 for the handshake, 77 for the reading, and so on.
- The second way opens the conversation once. After that a reading costs its own frame and the "got it", if each one is confirmed by itself and nothing gets lost.
- `static_cast<double>` comes before the multiplication. With a large number of readings, `bytes * per_day` would not fit into an `int`.

## Run it

Without an argument it assumes one reading per minute:

```text
pi@sentinel:~/course/code $ ./build/m06/envelope_cost
one reading: 11 bytes          frames  bytes   KB per day
TCP, a new conversation each        8    555        799.2
TCP, one that stays open            2    143        205.9
UDP                                 1     53         76.3
```

At home nobody cares about 800 KB. A device with a mobile contract does. And the handshake costs more than bytes: the reading has to wait until a question and an answer have crossed the whole distance. So a good device opens **one** conversation and keeps it. Yours will.

These are the sizes that tcpdump sees. On a real cable the hardware adds a few bytes to every frame, so many small frames are a little worse still.

UDP is the cheapest. For a command that must not get lost, it is the wrong place to save.

## What TCP doesn't promise

"Got it" comes from the **kernel** of the other machine. It means that the bytes have arrived there. Whether the program has read them, understood them and switched on the LED, TCP doesn't know. If you need to know, the program has to answer, in your own words. In module 09 you design such an answer.

## See it in a window: Wireshark

tcpdump can write frames to a file, and **Wireshark**, a free program for your laptop, shows them with every layer unfolded. (Without a laptop, read on at the limit below: `peel_frame` has shown you the same envelopes.) You need the three SSH windows from the phone call once more. In the second one, make an empty file with a name that nobody uses yet, and record into it:

```text
$ file=$(mktemp /tmp/reading-XXXXXX.pcap); echo "$file"
/tmp/reading-jlkILe.pcap
$ sudo tcpdump -i lo -w - port 9000 > "$file"
```

`-w -` sends the recording to the standard output, and `>` puts it into your new file. The six characters in the name are different each time, so nothing gets overwritten.

The listener from before has ended with its conversation. So start a new one in the first window, and then send from the third:

```text
$ nc -l 9000
```

```text
$ echo temp=21.50 | nc -N 192.168.1.50 9000
```

When the listener has printed the reading, wait two more seconds, and stop the recording with Ctrl-C. tcpdump gets the frames in batches: we stopped it after half a second once, and it had saved nothing. It should say `8 packets captured`, or about that. Then fetch the file. This command runs on the laptop, with the name that `echo` showed you and the address that you log in with. The point at the end means "into this folder":

```text
laptop $ scp pi@sentinel.local:/tmp/reading-jlkILe.pcap .
```

Open it, and look for the line with `Len=11`. That counts your data. (The column `Length` shows 77 there, the whole frame with its envelopes.) Click on it. There are the envelopes from lesson 1, and in them `temp=21.50`, readable for everybody. Whoever sits on the way can read it just like you. Module 16 puts an end to that.

> **Pi 4B limit:** A recording writes to the microSD card, and a busy network fills it quickly. Record to `/tmp`, use a filter such as `port 9000`, and stop as soon as you have what you need.

> **On the bench:** Send a real reading to your laptop. On the laptop run `nc -l 9000` (on Windows `ncat -l 9000`), on the Pi `cat /sys/class/thermal/thermal_zone0/temp | nc -N LAPTOP-ADDRESS 9000`. If it fails or hangs, go through the four points of lesson 10. **No laptop?** Listen in a second SSH window, and send to `127.0.0.1`.

## Check yourself

1. Your device has to receive the command "switch on the red LED". TCP or UDP?

<details><summary>Answer</summary>TCP. If a command gets lost with UDP, nobody notices, unless you build the confirmation yourself.</details>

2. A device sends one small reading per second over TCP, and opens a new conversation each time. Everything goes as in our recording, and nothing gets lost. How many frames per second is that? And with one conversation that stays open?

<details><summary>Answer</summary>Eight, and two: the reading, and "got it". These are the numbers of our recording, and not fixed prices. A lost frame costs extra, and one "got it" may confirm several readings.</details>

3. The other side has confirmed your data with "got it", and then its program crashes. Is your reading safe?

<details><summary>Answer</summary>You can't know. The kernel over there had it. Whether the program had read and stored it, only the program could have told you.</details>

## Recap

- TCP agrees, confirms and repeats. UDP sends once and forgets.
- In our recording a conversation for a single reading took eight frames. One that stays open needs about two per reading.
- TCP's "got it" comes from the machine, not from the program.

The server has the reading. Now it wants to send something back, to `192.168.1.50`. There are millions of them.
