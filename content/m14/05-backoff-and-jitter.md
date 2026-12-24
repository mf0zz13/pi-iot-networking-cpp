# Trying again without starting a stampede: backoff and jitter

**Where we are.** Lesson 3 gave you a connection attempt that ends, lesson 4 a way to notice that a connection is dead. What is left is one number: how long to wait before the next attempt. It looks like the easiest part of the module. It is the one that can bring down your own server.

## After the power cut

Think of a street after a power cut. The lights come back, and in the same second every fridge, heater and boiler starts up. The load is higher than on any normal day, and the fuse blows again.

Your devices are the fridges. A hub serves 1,000 of them. It restarts, and all 1,000 lose their connection *in the same moment*. If each follows the same rule, they all come back in the same moment, too, again and again. The software has made them march in step.

## Three rules, one after the other

**Rule 1: always wait 5 seconds.** This is easy to write. But a hub that has been away for a day gets 17,280 useless attempts from each device. For a long failure 5 seconds are far too eager.

**Rule 2: double the delay after each failure.** Start with 1 second, then 2, 4, 8, and stop growing at a maximum.

> **Key term — exponential backoff:** after every failure in a row, wait twice as long as before, up to a maximum. After a success, start again with the shortest delay.

A short hiccup is repaired within a second or two. A long failure costs one attempt per minute. But the devices still march in step: all wait 1 second, all wait 2 seconds.

**Rule 3: add chance.** The doubled value is only an upper limit, the *ceiling*. The real delay is drawn at random between half the ceiling and the ceiling.

> **Key term — jitter:** a random part in a delay. It spreads out devices that would otherwise all act in the same moment.

With a first delay of 1 s and a maximum of 60 s. The lost connection itself counts as failure 1, and each attempt that fails after it adds one:

| Failures in a row | Ceiling | Delay is somewhere in |
|---|---|---|
| 1 (the loss) | 1 s | 0.5 to 1 s |
| 2 | 2 s | 1 to 2 s |
| 3 | 4 s | 2 to 4 s |
| 4 | 8 s | 4 to 8 s |
| 5 | 16 s | 8 to 16 s |
| 6 | 32 s | 16 to 32 s |
| 7 and more | 60 s | 30 to 60 s |

Why not draw from 0 to the ceiling? Some projects do, and it spreads even better. But then a device can get 0.01 seconds after the tenth failure. With "half to full", a delay stays recognisable: after many failures it is never short.

## See it in C++

`demos/stampede.cpp` simulates 1,000 devices. The hub goes away at second 0 and comes back at second 30. It can welcome 100 devices per second; everyone above that is turned away and has to try again later. No network is involved, and no real time passes.

```cpp
// 1000 devices lose the same hub in the same moment. How do they come back?
// Nothing is sent anywhere: this is a simulation, and it is over in an instant.
#include <algorithm>
#include <functional>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <queue>
#include <random>
#include <string>
#include <vector>

constexpr int kDevices = 1000;
constexpr int kHubReturns = 30'000;     // ms: how long the hub is away
constexpr int kHubCapacity = 100;       // new connections it can handle per second
constexpr int kBase = 1'000, kMax = 60'000;   // ms: first and longest delay

using Random = std::mt19937;            // a random number generator from <random>
// How long to wait now, in ms. `earlier` = how many delays this device has had already.
using Policy = std::function<int(int earlier, Random&)>;

int fixed_delay(int, Random&) { return 5'000; }

int doubling(int earlier, Random&) {
  int ceiling = kBase;
  while (earlier-- > 0 && ceiling < kMax) ceiling *= 2;
  return std::min(ceiling, kMax);
}

int doubling_with_jitter(int earlier, Random& random) {
  const int ceiling = doubling(earlier, random);
  return std::uniform_int_distribution(ceiling / 2, ceiling)(random);   // both ends included
}

struct Attempt {
  int time, device, delays;   // delays = how many this device has had, this one included
  bool operator>(const Attempt& other) const {   // earliest first; the device decides a draw
    return time != other.time ? time > other.time : device > other.device;
  }
};

void simulate(const std::string& name, const Policy& delay) {
  Random random(14);   // a fixed seed: the same "random" numbers in every run
  std::priority_queue<Attempt, std::vector<Attempt>, std::greater<>> next;
  // Second 0: everybody loses the hub. That is failure 1, and no delay came before it.
  for (int device = 0; device < kDevices; ++device) next.push({delay(0, random), device, 1});

  std::vector<int> arrivals, served;   // per second, counted from the moment of the failure
  int last_online = 0, total = 0;
  while (!next.empty()) {
    const Attempt now = next.top();
    next.pop();
    const auto second = static_cast<std::size_t>(now.time / 1000);
    if (arrivals.size() <= second) {
      arrivals.resize(second + 1);
      served.resize(second + 1);
    }
    ++arrivals[second];
    ++total;
    if (now.time >= kHubReturns && served[second] < kHubCapacity) {
      ++served[second];
      last_online = now.time;
    } else {   // the hub is away, or has too much to do: try again later
      next.push({now.time + delay(now.delays, random), now.device, now.delays + 1});
    }
  }

  constexpr int hub_seconds = kHubReturns / 1000;
  const auto hub_back = arrivals.begin() + hub_seconds;
  std::cout << "\n" << name << "\n  attempts in the worst second after the hub is back: "
            << *std::max_element(hub_back, arrivals.end()) << "\n  attempts in total: " << total
            << "\n  last device online: " << (last_online - kHubReturns) / 1000
            << " s after the hub came back\n";
  arrivals.resize(std::max<std::size_t>(arrivals.size(), 70));
  for (auto from = hub_seconds; from < 70; from += 5) {   // a picture of the first 40 seconds
    const auto start = arrivals.begin() + from;
    const int five_seconds = std::accumulate(start, start + 5, 0);
    std::cout << "  " << from << " s " << std::setw(5) << five_seconds << " "
              << std::string(static_cast<std::size_t>((five_seconds + 24) / 25), '#') << "\n";
  }
}

int main() {
  simulate("every 5 seconds", fixed_delay);
  simulate("doubling, no jitter", doubling);
  simulate("doubling, with jitter", doubling_with_jitter);
}
```

- `Policy` is the only thing that differs between the three runs: a function that says how long to wait now. Its argument is the number of delays this device has had *before*, so one less than the number of failures in the table. At the loss it is 0, and `doubling(0)` gives a ceiling of 1 s. After the first attempt that fails it is 1, and `doubling(1)` gives 2 s. `Backoff` in the lab counts the same way.
- `std::priority_queue` always hands out the entry that is on top. With `std::greater<>` that is the smallest, so here the earliest attempt. The simulation jumps from one attempt to the next, whatever the time between them.
- `std::uniform_int_distribution(a, b)` draws whole numbers from `a` to `b`, both included, each equally likely. It needs a source of randomness: `std::mt19937`, which you know from module 10. Here `a` and `b` are `int`, so it draws an `int`. For another integer type, write the type in angle brackets: `std::uniform_int_distribution<std::int64_t>(a, b)`. You need that for milliseconds, because `count()` returns a 64-bit number.
- The seed is fixed, so that you and I see the same numbers. In a real device a fixed seed would be a disaster. All 1,000 would draw *the same* "random" delays and march in step again. Real devices take their seed from `std::random_device`.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m14/stampede
every 5 seconds
  attempts in the worst second after the hub is back: 1000
  attempts in total: 10500
  last device online: 45 s after the hub came back
  30 s  1000 ########################################
  35 s   900 ####################################
  40 s   800 ################################
  45 s   700 ############################
  50 s   600 ########################
  55 s   500 ####################
  60 s   400 ################
  65 s   300 ############

doubling, no jitter
  attempts in the worst second after the hub is back: 1000
  attempts in total: 9500
  last device online: 513 s after the hub came back
  30 s  1000 ########################################
  35 s     0
  40 s     0
  45 s     0
  50 s     0
  55 s     0
  60 s   900 ####################################
  65 s     0

doubling, with jitter
  attempts in the worst second after the hub is back: 82
  attempts in total: 6000
  last device online: 31 s after the hub came back
  30 s     3 #
  35 s    93 ####
  40 s   244 ##########
  45 s   312 #############
  50 s   266 ###########
  55 s    81 ####
  60 s     1 #
  65 s     0
```

Read the "worst second" lines first. Without jitter, 1,000 devices arrive in one second, ten times what the hub can take. With jitter the worst second has 82, and nobody is turned away.

The second picture is the instructive one. Doubling alone is *worse* than the simple rule. The 900 who were turned away all wait the same 32 seconds, come back together, and 100 get in. Then 800 wait a minute. The last device is back after more than eight minutes. With jitter it takes 31 seconds.

There is a price. With jitter the first device returns only a few seconds after the hub, and most need 10 to 25 seconds. That is the doubling at work: after 30 seconds of failure the delays are already long. If your device must be back faster, choose a smaller maximum. If you have more devices, choose a larger one.

And the model is kind. Our hub turns people away cleanly and serves 100 at the same time. A real one gets slower for everybody when it is overloaded, and sometimes it falls over again.

> **Pi 4B limit:** A Pi 4B makes a good hub for a house, and each new connection costs it work. With encryption, from module 16 on, it costs a lot more. Jitter in the devices is cheaper than a bigger hub.

## When may you start again from the beginning?

After a success, `reset()`. But what is a success?

It is tempting to say: when `connect` worked. Think of the frozen program from lesson 4. Its kernel still accepts connections, and they wait in the queue. So `connect` succeeds, a few seconds of silence follow, you hang up, you reset, you connect again after a second. The backoff never grows, and you knock on a dead door all day.

So reset only after the first **answer from the program**: in our protocol, the first Pong. A connection is a promise. An answer is a fact.

```text
      connect ok           first Pong
 ---------+--------------------+-------------> time
          |                    |
    still "connecting"      "online"
    yellow LED              green LED
    backoff untouched       backoff.reset()
```

> **Common mistake:** Computing the ceiling as `base * (1 << failures)`. After 31 failures the shift leaves the range of an `int`, and the product becomes negative. A `std::min` with the maximum does not help, because a negative number is smaller than any maximum. How long do 31 failures take? The first six delays add up to about 47 seconds. After that a delay is 45 seconds on average, and 25 of them are 19 minutes. So the bug strikes after about 20 minutes offline. That is not a rare case. It is every evening when somebody switches off the router.

Double step by step instead, and stop at the maximum. A library also has to cope with a very large maximum, where even one doubling too many overflows. So look *before* you double: if the ceiling is already more than half the maximum, its double would be above the maximum. Then take the maximum itself, and do not multiply at all.

> **On the bench:** Change `kHubReturns` to 5'000 and build again. The hub is away for only five seconds. How do the three rules compare now? Then change the seed and check that the picture stays the same, although every number differs a little.

## Check yourself

1. Base 1 s, maximum 60 s, four failures so far, and now the fifth. Between which times does the delay lie?

<details><summary>Answer</summary>The ceilings are 1, 2, 4, 8, 16. So for the fifth failure it lies between 8 and 16 seconds.</details>

2. A colleague uses jitter, with the seed 42 in every device. What happens after a hub restart?

<details><summary>Answer</summary>All devices draw the same sequence of numbers and come back at the same moments. It is as if there were no jitter.</details>

3. Your log shows "connected", 4 seconds later "the hub is silent", and this every five seconds, all night. Which line of code is in the wrong place?

<details><summary>Answer</summary>The <code>reset()</code> of the backoff. It runs after <code>connect</code>, and it belongs after the first answer.</details>

## Recap

- Double the delay after each failure up to a maximum, so that long failures cost little.
- Draw the real delay at random from the upper half, so that devices do not march in step.
- Reset only after the other program has answered.

Now you have all the parts. In the tutorial you build the desk, the side that watches over many devices. In the lab you build the device that never needs a visit.
