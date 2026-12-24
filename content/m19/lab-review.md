# Lab walkthrough: a router of your own

If `./check.sh 19` passes with and without `SAN=1`, your version is right. Compare the decisions. The reference solution is in `m19-pi-router/lab/solution/`.

## TODO 1: open_tun

```cpp
inline TunDevice open_tun(const std::string& name = "", bool tap = false) {
  ifreq request{};
  // Check first: a silently shortened name would create a different interface than you asked for.
  if (name.size() >= sizeof request.ifr_name) {
    errno = ENAMETOOLONG;
    throw_errno("interface name '" + name + "'");
  }
  std::memcpy(request.ifr_name, name.data(), name.size());  // the rest is already zero
  // IFF_NO_PI: without it the kernel puts 4 extra bytes in front of every packet.
  request.ifr_flags = static_cast<short>((tap ? IFF_TAP : IFF_TUN) | IFF_NO_PI);

  UniqueFd fd(::open("/dev/net/tun", O_RDWR | O_CLOEXEC));
  if (!fd) throw_errno("open /dev/net/tun");
  if (::ioctl(fd.get(), TUNSETIFF, &request) < 0)
    throw_errno("create tun/tap interface (needs root or CAP_NET_ADMIN)");
  return TunDevice{std::move(fd), request.ifr_name};
}
```

The struct `ifreq` works in both directions, like the ones for GPIO in module 03. We put a wish in, and the kernel writes the result over it.

**Wrong versions and what the tests say:**

| Mistake | Message |
|---|---|
| `>` instead of `>=` | `open_tun("sixteen-letters!") gave error 0 (Success), expected ENAMETOOLONG` |
| `return {…, name}` | `open_tun() reported the name '', expected tun0 or similar` |
| `IFF_NO_PI` forgotten | `Those 4 extra bytes mean that IFF_NO_PI is missing.` |

The first one is off by a single byte. 16 characters fill the field and leave no room for the zero at the end. The last two are seen only if the tests may create interfaces. If yours were skipped, run `test_tun` once with `sudo`.

## TODO 2: RoutingTable::lookup

```cpp
  std::optional<int> lookup(Ipv4Addr address) const {
    const Route* best = nullptr;
    for (const auto& route : routes_) {
      if (!route.network.contains(address)) continue;
      if (best == nullptr || route.network.prefix > best->network.prefix) best = &route;
    }
    if (best == nullptr) return std::nullopt;
    return best->port;
  }
```

One pass, no sorting. The default route needs no line of its own. It contains everything and loses against everyone.

**Wrong version:** return the first route that fits. It works as long as you add the special routes before the general ones, and then one day somebody adds them in the other order:

```text
lookup(10.1.2.3) gave 0, expected 3. The routes were added with
the shortest prefix first.
```

The test fills two tables in opposite order for this reason. Taking the *last* one that fits fails in the second table.

## TODO 3: decrement_ttl

```cpp
inline bool decrement_ttl(std::span<std::uint8_t> ipv4_packet) {
  ByteReader reader(ipv4_packet);
  const auto header = Ipv4Header::parse(reader);
  if (header.ttl <= 1) return false;

  constexpr std::size_t kTtl = 8, kChecksum = 10;  // byte offsets in the IPv4 header
  const std::uint32_t before = (header.ttl << 8) | header.protocol;  // TTL shares its word
  const std::uint32_t after = before - 0x0100;
  std::uint32_t sum = (~header.checksum & 0xFFFF) + (~before & 0xFFFF) + after;
  while (sum > 0xFFFF) sum = (sum & 0xFFFF) + (sum >> 16);
  const std::uint32_t checksum = ~sum & 0xFFFF;

  ipv4_packet[kTtl] = static_cast<std::uint8_t>(header.ttl - 1);
  ipv4_packet[kChecksum] = static_cast<std::uint8_t>(checksum >> 8);
  ipv4_packet[kChecksum + 1] = static_cast<std::uint8_t>(checksum & 0xFF);
  return true;
}
```

The three terms are the three steps from lesson 2: the old sum, `before` out, `after` in. `~header.checksum` turns the `uint16_t` into an `int` first and flips 32 bits, so `& 0xFFFF` is necessary. The bytes are written only when everything is known. That is how "returns `false` and changes nothing" comes for free.

**Wrong version 1:** set the checksum to 0 and compute it again. It passes five of the six tests. The sixth sends a damaged packet:

```text
the header arrived damaged and left with a fitting checksum.
```

**Wrong version 2:** add `0x0100` and cut to 16 bits. Most packets survive that. One in 256 or so does not: `TTL 11, protocol 115: the header checksum does not fit any more`. In practice you would see a connection that "sometimes loses a packet", and look for the fault in the Wi-Fi for days. That is why the test tries thousands of headers.

**Wrong version 3:** `if (header.ttl == 0) return false;`. Then a packet with TTL 1 leaves with TTL 0: `This packet may not travel on.`

## TODO 4 and 5: MacTable

```cpp
  void learn(MacAddr mac, int port, TimePoint now) {
    if (mac.bytes[0] & 0x01) return;
    if (entries_.size() >= kMaxEntries && !entries_.contains(mac)) {
      std::erase_if(entries_, [&](const auto& item) { return now - item.second.seen > max_age_; });
      if (entries_.size() >= kMaxEntries) return;
    }
    entries_[mac] = {port, now};
  }

  std::optional<int> lookup(MacAddr mac, TimePoint now) const {
    const auto found = entries_.find(mac);
    if (found == entries_.end() || now - found->second.seen > max_age_) return std::nullopt;
    return found->second.port;
  }
```

`entries_[mac] = …` does three jobs: a new device, a moved device, and a new sign of life. With `insert` instead, only the first would work. `insert` leaves an existing entry as it is, and three tests fail.

`lookup` checks the age itself. It does not rely on `learn` having cleaned up, because `learn` cleans only when the table is full.

**A wrong version people write:** `if (entries_.size() >= kMaxEntries) …` without `!entries_.contains(mac)`. Then a full table freezes: `The table is full, but a device that is in it can still move.`

Why not throw out the oldest entry when the table is full? Then an attacker with invented addresses would push out your real devices one after the other. Here the devices that were there first stay. The rest is flooded, slow but correct.

The time comes in as a parameter. The test moves its clock by 301 seconds in no time at all.

## TODO 6 and 7: NatTable

```cpp
  Endpoint outbound(Endpoint inside) {
    const auto found = public_ports_.find(inside);
    if (found != public_ports_.end()) return {public_ip_, found->second};
    if (next_port_ > 65535) throw std::runtime_error("NatTable: no public ports left");
    const auto port = static_cast<std::uint16_t>(next_port_++);
    public_ports_[inside] = port;
    insides_[port] = inside;
    return {public_ip_, port};
  }

  std::optional<Endpoint> inbound(std::uint16_t public_port) const {
    const auto found = insides_.find(public_port);
    if (found == insides_.end()) return std::nullopt;
    return found->second;
  }
```

There are two maps with the same pairs, one for each direction. That costs some memory and makes both questions quick.

The order in `outbound` matters: known endpoints first, then the question whether ports are left. If you ask the other way round, a full table also cuts the connections that already exist.

**Wrong version 1:** always hand out a new port. `the second packet of the same inside endpoint got port 40002, the first one had 40000`. No TCP connection survives its second packet.

**Wrong version 2:** a `std::uint16_t` as the counter. After 65535 comes 0. Port 0 is not a real port, and the next ones belong to other programs: `expected nat.outbound(three) to throw std::runtime_error`.

Look at `translate.hpp` now. It asks your table and then does what `rewrite` did in lesson 4. For a ping, which has no port, the id takes its place.

## TODO 8: decide

```cpp
inline Decision decide(const nk::RoutingTable& routes, std::span<std::uint8_t> packet) {
  try {
    nk::ByteReader in(packet);
    const auto ip = nk::Ipv4Header::parse(in);
    if (nk::internet_checksum(packet.first(ip.header_length())) != 0) return {Verdict::Damaged};
    const auto port = routes.lookup(ip.dst);
    if (!port) return {Verdict::NoRoute};
    if (!nk::decrement_ttl(packet)) return {Verdict::Expired};
    return {Verdict::Forward, *port};
  } catch (const nk::ParseError&) {
    return {Verdict::Damaged};   // a stranger's bad packet must not stop the router
  }
}
```

These few lines are a router. `decrement_ttl` stands last because it is the only one that changes something. All questions that can say "no" without touching the packet come before it.

**Wrong versions and what the tests say:**

| Mistake | Message |
|---|---|
| TTL before the route | `a packet for 192.0.2.1: the verdict is right, but the packet was changed` |
| checksum over 20 bytes only | `a healthy packet with a route got the verdict Damaged` (it has options) |
| no `catch` | `unexpected exception: IPv4: version is not 4` |

Why no message to the sender of a damaged packet? We cannot trust a single field in it, and that includes the sender's address.

## Your router at work

From the PC, with `NK_SIM=1`; the lamps are left out. Left pings right twice, once with TTL 1, and then an unknown network:

```text
tunL > tunR  ttl 63 ICMP 10.1.0.2 > 10.2.0.2 echo request id=22665 seq=1
tunR > tunL  ttl 63 ICMP 10.2.0.2 > 10.1.0.2 echo reply id=22665 seq=1
tunL dropped, time to live is used up: ttl 1 ICMP 10.1.0.2 > 10.2.0.2 echo request id=22666 seq=1
tunL dropped, no route: ttl 64 ICMP 10.1.0.2 > 192.0.2.1 echo request id=22667 seq=1
```

And a TCP connection with `--hide`. The first line shows how it leaves, the second how the answer arrives inside:

```text
tunL > tunR  ttl 63 TCP 10.2.0.1:40000 > 10.2.0.2:9000 [SYN] 0 bytes
tunR > tunL  ttl 63 TCP 10.2.0.2:9000 > 10.1.0.2:57200 [SYN ACK] 0 bytes
```

`right` believes that it talks to 10.2.0.1, port 40000. `left` believes that it talks directly to `right`. Only your table knows better.

`tunrouter.cpp` translates in a fixed order: arriving packets **before** `decide`, leaving packets **after** it. An answer is addressed to 10.2.0.1. If the routing table saw it first, it would send it back to where it came from. The kernel has the same order. Its hooks are called `prerouting` and `postrouting`, and now the names explain themselves.

## Where this goes next

- **Sentinel does not route**, so it will not include these two headers. It lives *behind* a router, and you now know what that means: it must connect outwards, and it must say something from time to time, or its entry in somebody's NAT table disappears.
- **The rooms stay useful.** With `ip netns` and a TUN device you can test how a program behaves when the network fails, without pulling a cable and without risking your SSH session.
- **The pattern of `decide`** comes back in module 20. Data in, decision out, no descriptors: the device's states will be built like this, and tested like this.
