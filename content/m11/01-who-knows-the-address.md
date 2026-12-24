# Who knows the address? Names, zones and resolvers

**Where we are.** In module 10 a finder asked a multicast group "who is there?", and your Pi answered. That works in your house. It does not work for a server on another continent, because routers do not pass such questions on. In module 07 you gave a name to `nk::resolve()` and got addresses back. Somebody answered that question, and we did not ask who. In this module you find out, and you write that part yourself.

## A phone book that nobody owns

Suppose one company kept a list of all names on the internet. It would have to answer every device on Earth and take in every change, every second. If it failed, everything would fail.

So the list is split. Think of a large organisation with no central phone book. The front desk knows only the department heads. A department head knows only the team leads. The team lead knows your colleague's number. You ask three people, and nobody needed the whole list.

> **Key term — DNS:** the Domain Name System, the internet's shared list of names. It is split over very many servers, and each server answers only for its own part.

## The tree, exactly

Read a name from right to left. Every dot is one step down a tree:

```text
                  .            (the root)
           _______|_______
          |       |       |
         com     org     arpa
        __|_________
       |            |
    example    raspberrypi
       |
      www      = www.example.com
```

> **Key term — zone:** the part of the tree that one organisation looks after, on its own servers. A zone can hand a branch below it to somebody else. That is called **delegation**.

The servers of a zone are the **authority** for it: what they say about it is the original, not a copy.

Your Pi does not walk down the tree itself. It leaves that to a helper.

> **Key term — resolver:** a server that finds answers for others. It walks down the tree, and it remembers what it learned.

| Who | What it does | In your house |
|---|---|---|
| client | asks one server, waits for the final answer | your Pi, soon with your own code |
| resolver | walks down the tree, keeps copies | your router passes questions on to one, often at your internet provider |
| authority | knows its own zone only | on the internet |

How long may a resolver keep a copy? The owner of the name decides that.

> **Key term — TTL:** time to live, the number of seconds for which an answer may be kept. After that, the resolver must ask again.

A long TTL saves questions. A short one lets the owner move a server quickly. If you change an address with a TTL of 86400, some people will use the old one for another day. Shortening the TTL together with the address does not help them: a copy lives by the TTL it was **fetched** with. So owners shorten the TTL first, wait until the old one has run out, and only then move the server.

> **Pi 4B limit:** The Pi 4B has no battery-backed clock, so after a power cut its date is wrong until it has asked a time server over the network. A TTL does not mind. It says "for 300 seconds from now", not "until 14:05". A monotonic clock, `steady_clock` from module 02, measures that correctly on a Pi whose date is nonsense. It has to work this way: the Pi must look up the name of the time server **before** it can know the time.

## See it in C++

`demos/walk_tree.cpp` plays resolver. The servers are tables in memory, so you can watch the walk without a network. The walk starts at the root and follows each hint. Every reply goes into a cache, together with the moment at which it expires.

```cpp
// How a resolver finds an address: it walks down the tree of names and remembers what it hears.
// The "servers" here are only tables in memory. Nothing is sent.
#include <chrono>
#include <iostream>
#include <map>
#include <stdexcept>
#include <string>
#include <thread>  // only for std::this_thread::sleep_for
#include <utility>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

struct Reply {
  bool referral;             // true: "I don't know, ask the servers of this zone"
  std::string value;         // the zone to ask next, or the final address
  std::chrono::seconds ttl;  // how long this may be remembered
};

// What each server knows. Nobody knows everything.
const std::map<std::string, std::map<std::string, Reply>> servers = {
    {".", {{"com", {true, "com", 172800s}}}},
    {"com", {{"example.com", {true, "example.com", 172800s}}}},
    {"example.com", {{"www.example.com", {false, "93.184.216.34", 2s}}}},
};

bool is_inside(const std::string& name, const std::string& zone) {
  return name == zone || name.ends_with("." + zone);
}

class Resolver {
 public:
  std::string lookup(const std::string& name) {
    std::string zone = ".";
    // Start as far down the tree as memory allows.
    for (const auto& [known, entry] : cache_) {
      if (Clock::now() >= entry.expires || !is_inside(name, known)) continue;
      if (!entry.reply.referral) {
        std::cout << "  from memory\n";
        return entry.reply.value;
      }
      if (known.size() > zone.size()) zone = known;
    }
    while (true) {
      const auto [about, reply] = ask(zone, name);
      cache_[about] = {reply, Clock::now() + reply.ttl};
      if (!reply.referral) return reply.value;
      zone = reply.value;
    }
  }

 private:
  struct Entry {
    Reply reply;
    Clock::time_point expires;
  };

  std::pair<std::string, Reply> ask(const std::string& zone, const std::string& name) {
    for (const auto& [about, reply] : servers.at(zone)) {
      if (!is_inside(name, about)) continue;
      std::cout << "  ask a server for \"" << zone << "\": "
                << (reply.referral ? "try the servers for " : "the address is ") << reply.value
                << "\n      (remember for " << reply.ttl.count() << " s)\n";
      return {about, reply};
    }
    throw std::runtime_error(name + " does not exist");
  }

  std::map<std::string, Entry> cache_;
};

int main() {
  Resolver resolver;
  const auto show = [&resolver](const std::string& when) {
    std::cout << when << "\n";
    const std::string address = resolver.lookup("www.example.com");
    std::cout << "  = " << address << "\n";
  };
  show("first lookup");
  show("right after that");
  std::this_thread::sleep_for(2100ms);
  show("two seconds later");
}
```

The lines that matter:

- `servers` holds three tables. No table contains the whole answer. The root knows only who is responsible for `com`.
- `Reply::referral` is the difference between "ask over there" and "here it is". Real DNS answers make the same distinction.
- `is_inside` compares from the right, and it includes the dot. Without the dot, `badexample.com` would count as part of `example.com`.
- `Clock::now() + reply.ttl` turns "for 2 seconds" into a point in time on the monotonic clock.
- `lookup` first looks through the cache for the longest known zone that contains the name. That is why it can skip the first two steps later.

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m11-dns -B build/m11
pi@sentinel:~/course/code $ cmake --build build/m11 -j2
pi@sentinel:~/course/code $ ./build/m11/walk_tree
first lookup
  ask a server for ".": try the servers for com
      (remember for 172800 s)
  ask a server for "com": try the servers for example.com
      (remember for 172800 s)
  ask a server for "example.com": the address is 93.184.216.34
      (remember for 2 s)
  = 93.184.216.34
right after that
  from memory
  = 93.184.216.34
two seconds later
  ask a server for "example.com": the address is 93.184.216.34
      (remember for 2 s)
  = 93.184.216.34
```

Three questions the first time, none the second time, one the third time. The address had expired, but the way to the right server had not. This is why the servers at the root survive: they are asked rarely.

## Ask the real thing: dig

`dig` sends a DNS question and prints everything that comes back. Install it once with `sudo apt install bind9-dnsutils`. Your user may run it; no `sudo` is needed.

The bench where this text was written has no access to public DNS servers. So the output below is `dig` reading a **recorded** answer: a real one, which we take apart by hand in lesson 3. We played it back on the same machine, which is why the server is `127.0.0.1`. The output is shortened. On your Pi, type `dig +noedns www.example.com`:

```text
;; Got answer:
;; ->>HEADER<<- opcode: QUERY, status: NOERROR, id: 25774
;; flags: qr rd ra; QUERY: 1, ANSWER: 1, AUTHORITY: 0, ...

;; QUESTION SECTION:
;www.example.com.      IN  A

;; ANSWER SECTION:
www.example.com.  21147  IN  A  93.184.216.34

;; Query time: 0 msec
;; SERVER: 127.0.0.1#5310(127.0.0.1) (UDP)
;; MSG SIZE  rcvd: 49
```

Read the answer line as: name, TTL in seconds, `IN` for internet, type, value. **Type A** means "an IPv4 address". The option `+noedns` leaves out EDNS, a later extension with which a client says, among other things, that it can take larger answers. We do not need it, and without it the messages stay small. Your answer will look different, because the owner has changed the address since the recording.

> **On the bench:** Three things to try on the Pi. `cat /etc/resolv.conf` shows which server your Pi asks; NetworkManager wrote it there after DHCP told it. Run `dig +noedns example.com` twice, a few seconds apart, and watch the TTL count down: you are reading a copy that is getting old. Then `dig +trace +nodnssec www.example.com` walks down from the root, as our demo did. Some routers do not support this last one.

> **Common mistake:** Looking for `sentinel.local` in DNS. Names that end in `.local` are not in this tree. They are found with a multicast question on the local network, as you saw in module 10.

## Check yourself

1. The TTL of a name is 3600. You change its address. How long can a resolver still give out the old one?

<details><summary>Answer</summary>Up to an hour. A resolver that fetched the answer just before the change may keep it for 3600 seconds.</details>

2. Which servers know the address of `www.example.com` first-hand?

<details><summary>Answer</summary>Only the servers of the zone <code>example.com</code>. The root and <code>com</code> only know who to ask next. A resolver has a copy.</details>

3. Your internet connection is down, but a lookup still succeeds. How is that possible?

<details><summary>Answer</summary>The router or another resolver in your house answered from its cache. So an answer from the router does not prove that the internet can be reached. That is why the LED program in the lab asks a server <b>outside</b> your house, and not the router.</details>

## Recap

- DNS is a tree of names, and each zone is answered by its own servers.
- A resolver walks the tree for you and keeps copies for as long as the TTL allows.
- `dig` shows one question and one answer, with name, TTL, type and value.

You have seen what is asked. Next you build the question itself, byte by byte.
