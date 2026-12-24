# Somebody in the middle

**Where we are.** In module 15 your Pi got a page and an LED API that every browser can use. Both print a warning when they start: no password, no encryption, home network only. This module removes the reason for that warning. First you need to see what exactly is wrong with a plain connection.

## Who touches your bytes?

In module 06 you followed a packet from the Pi through your router and across the internet. At every stop, some machine holds the whole packet in its memory for a moment. That is how routing works, and nothing in TCP or IP stops that machine from reading the packet, or from changing it.

Think of a postcard. The postman can read it. A dishonest postman can also copy it in his own handwriting, with one word changed. You would never know, because a postcard carries nothing that could give him away.

Before you protect something, say what you protect it from. That is called a threat model, and it fits in a small table:

| The attacker can | Example | Which promise is broken |
|---|---|---|
| read along | learns when nobody is at home | secrecy |
| change bytes on the way | turns `red off` into `red on` | integrity |
| pretend to be the server | answers in its place | authenticity |
| cut or delay the line | the reading never arrives | none of the three |

> **Key term — threat model:** a short, written answer to the question "Who could do what to this system, and which of it do we defend against?"

The first three rows are the job of **TLS**, Transport Layer Security. It is the S in `https`. The fourth row is not: no mathematics repairs a cut cable. Your weapons there are the timeouts and the backoff of module 14.

TLS also does nothing against somebody who is already on your Pi. It protects the way, not the two ends.

## See it in C++

`demos/meddler.cpp` plays all three roles in one program. The LED desk is honest, the client is honest, and somebody sits between them. Such an attacker is called a man in the middle.

```cpp
// A conversation with somebody in the middle. All three play inside this one program:
//   the client  --->  the meddler  --->  the LED desk
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/framing.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;

void say(int fd, const std::string& line) { nk::send_all(fd, nk::as_bytes(line + "\n")); }

// One line, or "" if the peer hung up.
std::string hear(int fd) {
  nk::LineDecoder lines;   // from module 09
  std::array<std::uint8_t, 256> buffer;
  while (true) {
    if (const auto line = lines.next()) return *line;
    const std::size_t count = nk::recv_some(fd, buffer);
    if (count == 0) return "";
    lines.feed(nk::ByteView(buffer).first(count));
  }
}

// Honest. Does what it is told, and reports what it did.
void led_desk(int listener, nk::Bench& bench) {
  const nk::Accepted visitor = nk::tcp_accept(listener);
  const std::string order = hear(visitor.fd.get());
  bench.red->set(order == "red on");
  say(visitor.fd.get(), order == "red on" ? "OK red is on" : "OK red is off");
}

// Passes everything on, with small changes in both directions.
void meddler(int listener, std::uint16_t desk_port) {
  const nk::Accepted victim = nk::tcp_accept(listener);
  const nk::UniqueFd desk = nk::tcp_connect("127.0.0.1", desk_port);

  const std::string order = hear(victim.fd.get());
  std::cout << "meddler: heard \"" << order << "\", passing on \"red on\"" << std::endl;
  say(desk.get(), "red on");

  const std::string answer = hear(desk.get());
  std::cout << "meddler: heard \"" << answer << "\", passing on \"OK red is off\"" << std::endl;
  say(victim.fd.get(), "OK red is off");
}

int main() {
  try {
    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd desk_door = nk::tcp_listen(0);
    const nk::UniqueFd fake_door = nk::tcp_listen(0);
    const std::uint16_t desk_port = nk::local_port(desk_door.get());
    std::jthread desk([&] { led_desk(desk_door.get(), bench); });
    std::jthread middle([&] { meddler(fake_door.get(), desk_port); });

    // The client was sent to the wrong door. Nothing on this side can show it.
    const nk::UniqueFd fd = nk::tcp_connect("127.0.0.1", nk::local_port(fake_door.get()));
    std::cout << "client:  sending \"red off\"" << std::endl;
    say(fd.get(), "red off");
    const std::string answer = hear(fd.get());
    std::cout << "client:  the answer is \"" << answer << "\"" << std::endl;

    desk.join();
    std::cout << "bench:   the red LED is " << (bench.red->get() ? "ON" : "off") << std::endl;
    std::this_thread::sleep_for(3s);   // time to look at the breadboard
    bench.red->set(false);
  } catch (const std::exception& problem) {
    std::cerr << "meddler: " << problem.what() << "\n";
    return 1;
  }
}
```

- `led_desk` does what it is told and reports truthfully.
- `meddler` is a server towards the client and a client towards the desk. It reads whole lines, so it can edit them at leisure. You learned both halves in modules 07 and 08.
- The client connects to the wrong port. In real life it would get there through a forged DNS answer (module 11) or through a stranger's Wi-Fi hotspot.
- `std::jthread` waits for its thread in its destructor, as in module 12.

## Run it

This module needs the OpenSSL library and its headers. Install them once, then build:

```text
$ sudo apt install -y openssl libssl-dev
$ cd ~/course/code
$ cmake -S m16-tls -B build/m16
$ cmake --build build/m16 -j2
$ ./build/m16/meddler
```

This is a real run with simulated LEDs, so the red LED appears as text:

```text
client:  sending "red off"
meddler: heard "red off", passing on "red on"
[red] ON
meddler: heard "OK red is on", passing on "OK red is off"
client:  the answer is "OK red is off"
bench:   the red LED is ON
[red] off
```

> **On the bench:** Run it with the breadboard and look at the red LED while the client says it is off. It stays lit for three seconds. No error, no broken connection, no strange errno: from the client's side everything is perfect. (Without the breadboard, put `NK_SIM=1` in front of the command. This works for every program of the module.)

> **Safety:** The meddler only talks to itself, on loopback. Putting yourself between other people's devices is a crime in most countries, on your own street as well.

## Four tools

TLS is built from four tools. You will not write any of them. Cryptography that you invent yourself is the kind that gets broken. But you must know what each tool can do and what it cannot.

**1. The hash.** A hash function turns any amount of data into a short fingerprint. With SHA-256 it is always 32 bytes. The same data gives the same fingerprint. Change one letter, and everything changes:

```text
$ printf 'led red on' | sha256sum | cut -c1-32
1545c25c3afdecf471e27c59e6503587
$ printf 'led red On' | sha256sum | cut -c1-32
82e11d7339e99df0feabcef31b99869b
```

(`cut` keeps the first 32 of the 64 hex digits, so that a line fits on a phone.) Nobody knows a way to find two inputs with the same SHA-256 fingerprint. A hash has no secret in it, though. The meddler can change the message and calculate a new hash to go with it.

**2. The shared key.** With symmetric encryption, one secret key locks and unlocks. The ciphers that TLS uses today also seal every message: if one bit of it is changed, opening it fails. They are fast. The open question is how both sides get the same key when the meddler listens to every byte.

**3. The key pair.** Here two keys belong together. The **private key** never leaves its owner. The **public key** may be printed in a newspaper. They do two useful jobs:

- *Agreeing on a secret.* Each side makes a fresh key pair and sends the public half to the other. From its own private half and the other's public half, each side calculates the same shared key. A listener sees both public halves, and that is not enough to calculate it.
- *Signing.* The owner of a private key can make a **signature** for a message. Everybody who has the public key can check it, and nobody can make it without the private key.

**4. The certificate.** A signed statement about who owns a public key. It gets a lesson of its own, because of this:

```text
 client            meddler            desk
   | -- my half ---> |                  |
   | <- HIS half --- | -- his half ---> |
   |                 | <- desk's half - |
   |                 |                  |
   |==== key A =====>|==== key B ======>|
        encrypted         encrypted
```

If the client takes any public key that arrives, it agrees on a secret with the meddler. Then everything is encrypted beautifully, up to the meddler's desk and from there on.

> **Common mistake:** "It is encrypted, so it is safe." Encryption without knowing who is at the other end is a private conversation with a stranger.

| Tool | Gives you | Does not give you |
|---|---|---|
| hash | a fingerprint of the data | proof of who made it |
| shared key | secrecy and integrity, fast | a way to share the key |
| key pair | a shared key, or a signature | the owner's name |
| certificate | the owner's name | trust in the one who signed it |

> **Pi 4B limit:** Many processors have special instructions for AES, the most common shared-key cipher. The processor of the Pi 4B lacks them. A cipher called ChaCha20-Poly1305 was designed to be fast without help. Compare them on your Pi with `openssl speed -seconds 1 -evp aes-256-gcm` and `openssl speed -seconds 1 -evp chacha20-poly1305`. For a device that sends a few hundred bytes per minute, both are far more than enough, so we leave the choice to OpenSSL.

## Check yourself

1. The desk adds the SHA-256 hash of each answer. Does that stop the meddler?

<details><summary>Answer</summary>No. The meddler changes the answer, calculates the new hash and sends both. A hash needs no secret, so everybody can make a correct one.</details>

2. Client and server agree on a shared key with fresh key pairs, and nobody else has a copy of it. What can still be wrong?

<details><summary>Answer</summary>The client may have agreed on it with the wrong person. Nothing in the exchange says to whom the other public key belongs.</details>

3. Which row of the threat table stays open even with perfect TLS?

<details><summary>Answer</summary>Cutting or delaying the line. TLS lets you notice a cut, but it cannot deliver what does not arrive.</details>

## Recap

- Everybody on the path can read and change plain TCP, and neither end notices.
- TLS makes three promises: nobody reads along, nobody changes a byte, and the other end is who you think it is.
- The first two are worthless without the third.

Everything now hangs on one question: whose key is this? The next lesson answers it with a signature.
