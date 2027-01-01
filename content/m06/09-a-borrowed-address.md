# A borrowed address

**Where we are.** The Pi needs three things to reach the world: an address, a prefix and a default gateway (lessons 4 to 8). It has all of them, and you never typed one. This lesson shows who hands them out. Then you take the cable away, and watch how the Pi loses them again. A device has to survive that moment, so it is worth knowing exactly.

This lesson has no C++ program. The tutorial builds it.

## The cloakroom ticket

You arrive at a theatre and get a ticket with a number at the cloakroom. It is yours for the evening. Tomorrow somebody else has it. The number says nothing about you, only where your coat hangs tonight.

Your Pi's IP address is such a ticket.

> **Key term — DHCP:** the Dynamic Host Configuration Protocol. A machine that joins a network asks for an address, and a DHCP server lends it one. At home, the server runs in the case of your router.

> **Key term — lease:** the time for which the address is lent. Before it is over, the Pi asks to extend it.

## Four messages

How do you ask for an address if you have none yet? You shout into the room. This was recorded in the practice network. We shortened each message to its important parts:

| | From | To | Says |
|---|---|---|---|
| Discover | 0.0.0.0 | everybody | "I am new. Can anybody give me an address?" |
| Offer | 192.168.1.1 | the Pi | "Take 192.168.1.50" |
| Request | 0.0.0.0 | everybody | "I'll take 192.168.1.50" |
| Ack | 192.168.1.1 | the Pi | "It's yours, for 43,200 seconds" |

`0.0.0.0` as a sender means "I have no address yet". The request goes to everybody again, so that other DHCP servers know that their offers weren't chosen.

This is what the offer contained, as tcpdump printed it:

```text
Your-IP 192.168.1.50
Lease-Time (51), length 4: 43200
RN (58), length 4: 21600
Subnet-Mask (1), length 4: 255.255.255.0
Domain-Name-Server (6), length 4: 192.168.1.1
Default-Gateway (3), length 4: 192.168.1.1
```

| The Pi gets | It needs this for |
|---|---|
| address and mask | "near or far?" (lesson 6) |
| default gateway | everything far away (lesson 8) |
| name server | turning names into addresses (module 11) |
| lease, here 12 hours | asking again; `RN` for "renew" says: after half the time |

> **Common mistake:** Writing the Pi's address into a program or on a sticker. It is on loan, and after a holiday it may be another one. That is why you log in to `sentinel.local`, a name, and why your device will introduce itself on the network in module 10.

## Who does this on your Pi?

On Raspberry Pi OS a service called **NetworkManager** asks for the address, and enters it into the kernel. Its command is `nmcli`. We only look with it. Expected on the Pi, with your own values, and `wlan0` if you use Wi-Fi:

```text
$ nmcli -f IP4 device show eth0
IP4.ADDRESS[1]:                         192.168.1.50/24
IP4.GATEWAY:                            192.168.1.1
IP4.ROUTE[1]:                           dst = 192.168.1.0/24, nh = 0.0.0.0, mt = 100
IP4.ROUTE[2]:                           dst = 0.0.0.0/0, nh = 192.168.1.1, mt = 100
IP4.DNS[1]:                             192.168.1.1
```

You know every line by now. `nh` is the next hop, and `0.0.0.0` there means "none, deliver directly". `mt` is the metric.

> **Safety:** `nmcli` can also change your network, and a wrong change cuts your SSH session. In this module you use only commands with `show`.

## Pull the cable

Three things are involved, and they don't react at the same time.

**The hardware** notices at once. `carrier` goes to 0.

**The kernel** changes nothing in its routing table. It only makes a note. This is from the practice network, right after the cable was out. The address was typed in by hand there, so no DHCP program could interfere:

```text
$ cat /sys/class/net/eth0/carrier
0
$ ip route
default via 192.168.1.1 dev eth0 linkdown
192.168.1.0/24 dev eth0 proto kernel scope link src 192.168.1.50 linkdown
```

Eight seconds later the table was the same. `/proc/net/route` doesn't even contain the note: `default_route` from lesson 8 went on naming the router.

**NetworkManager** decides what it means. It doesn't act at once, because a cable can come loose for a second. According to its manual (`man NetworkManager.conf`, `carrier-wait-timeout`) it waits **six seconds**, unless somebody has set another time. Only then does it take the link for lost, and we expect it to remove the address and the routes that came from DHCP. We haven't measured that. So look at the last column of the table: only its first line is something that we saw. Expected on the Pi, with NetworkManager in charge of `eth0` and its default settings:

| After the pull | carrier | Default route through `eth0` | How we know |
|---|---|---|---|
| at once | 0 | still there, `linkdown` | seen in the practice network |
| after about 6 seconds | 0 | should be gone, and the address too | **predicted** from the manual |
| cable back in | 1, after a few seconds | should come back when DHCP has answered | **predicted** |

If the signal is back within these six seconds, the Pi should keep its address and its route, and only the carrier flickers. The kernel takes its note `linkdown` back by itself; we saw that in the practice network, too. You have to be quick, though: after the cable is in again, the two sides need a few seconds to agree on a speed, and those count too.

```visual
file: pulled-cable.html
caption: The signal, gone for 15 seconds or for 3. Which of the three rows change, and when?
text: Three rows show what the Pi has: the carrier (hardware), the default route via 192.168.1.1 (kernel), and the address 192.168.1.50 (NetworkManager). Above them stand the cable and a time line with the seconds since the signal went. The stretch from 0 to 6 seconds is marked "NetworkManager waits". You choose how long the signal is gone. That is longer than the cable is out: after plugging in, both sides first have to agree on a speed.
  No signal for 15 seconds, step 1: the cable is out, and the carrier goes to 0 at once. The kernel notes linkdown at the route. Route and address stay.
  Step 2, after 6 seconds: NetworkManager takes the address and the route away.
  Step 3, after 15 seconds: the signal is back, and the carrier is 1. eth0 still has no address and no route, so ordinary traffic can't use it. Only the messages of DHCP work without them.
  Step 4, some time later: DHCP has answered, and both are back.
  No signal for 3 seconds, step 1: the same as above.
  Step 2, after 3 seconds: the signal is back. The carrier is 1, and the note linkdown disappears. Route and address were there all the time.
  Step 3, after 6 seconds: nothing happens, because the signal is there.
  So the three rows change at three different times, and in the short case the Pi keeps its address. The picture is a simulation of the prediction above: the six seconds are the default from the manual of NetworkManager, and not from a measurement.
```

This order has a consequence for your programs: **the route is no proof of a link.** A program has to ask for both, the carrier and the route. The tutorial does that.

## Two ways out

If the Pi has cable *and* Wi-Fi, there are two default routes. The **metric** decides between routes that are equally precise, and two default routes are: the lower number wins. NetworkManager gives cables a lower one than Wi-Fi. This table is from the practice network, with the same numbers:

```text
$ ip route
default via 192.168.1.1 dev eth0 metric 100
default via 192.168.1.1 dev wlan0 metric 600
```

(We left out the two lines for the local network.)

Does Linux jump over to Wi-Fi when the cable is out? We tried it. We cut the software cable and asked the kernel which way it would take:

```text
$ ip route get 203.0.113.10
203.0.113.10 via 192.168.1.1 dev eth0 src 192.168.1.50 uid 0
    cache
```

Still `eth0`. A ping got no answer, although the second way was fine. The note `linkdown` doesn't count when the kernel chooses. As long as the route stands in the table, only the metric does. (Linux has a switch that changes this, `ignore_routes_with_linkdown`. Normally it is off.) Only when we removed the first route by hand, as we expect it from NetworkManager after its six seconds, did the packets go through `wlan0`.

> **Pi 4B limit:** Two interfaces are a reserve, but not a seamless one. For some seconds packets can get lost. Then the Pi speaks with **another address**, the one of the other interface, and conversations that ran under the old one break. A device program has to be ready to connect again. In module 14 you write that part.

> **On the bench:** Run `ip route`, and find `proto dhcp` ("learned by DHCP") and the metric. Then look at the lease: `ip addr show eth0` (or `wlan0`) has a line with `valid_lft`, the seconds that are left. Ask again after a minute, and compare.

## Check yourself

1. Why does the DHCP question go to everybody, and with the sender `0.0.0.0`?

<details><summary>Answer</summary>The Pi knows no DHCP server yet, and it has no address that it could give as the sender. The answer still finds it, because its MAC address stands in the question.</details>

2. A lease lasts 24 hours. When does the Pi ask for the first time whether it may keep the address?

<details><summary>Answer</summary>After half of the time, 12 hours. If nobody answers, there is plenty of time left to ask again.</details>

3. Somebody bumps against the cable, and the signal is gone for two seconds. Does the Pi's address change?

<details><summary>Answer</summary>Not with the default settings of NetworkManager: it waits six seconds before it takes a missing signal seriously. What becomes of the data that you send in these two seconds is another question. It depends on how you send it, and lesson 11 is about that.</details>

## Recap

- DHCP lends the Pi its address, prefix, gateway and name server, for a limited time.
- When the signal goes, the carrier changes at once. The route stays until NetworkManager removes it. By default it waits six seconds first.
- Between two default routes the lower metric wins, even if its cable is dead, as long as the route is in the table.

The packet has left the house, crossed some routers, and reached the server. Dozens of programs run there. Which one gets the reading?
