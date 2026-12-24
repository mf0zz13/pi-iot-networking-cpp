# After the handshake: streams, goodbyes and guests

**Where we are.** Your client now accepts only the right server, at the right time. In lesson 1 the meddler could also change bytes in the middle of a conversation. This lesson lets him try again on a sealed line. Then it answers two questions that you need for the lab: how does the rest of your code use such a connection, and how does the server find out who the client is?

## One interface, two kinds of pipe

In module 05 you hid three sensors behind one interface. Connections deserve the same. MQTT, your line protocols and HTTP don't care whether their bytes are encrypted. They want four things, and `nk/stream.hpp` lists them:

```cpp
struct Stream {
  virtual ~Stream() = default;
  virtual std::size_t read_some(std::span<std::uint8_t> buffer) = 0;   // 0 = closed properly
  virtual void write_all(ByteView data) = 0;
  virtual int fd() const = 0;                                          // for poll()
  virtual bool has_pending() const { return false; }
};
```

`TcpStream` does this with `recv_some` and `send_all` from module 07. `TlsStream` does it with OpenSSL. A function that takes a `Stream&` works with both.

```text
        your protocol (lines, SNP, HTTP ...)
                      |
                   Stream
                 /        \
         TcpStream        TlsStream
             |                |
             |             OpenSSL
              \              /
               TCP socket (fd)
```

## See it in C++

`demos/sealed_line.cpp` puts the meddler between two `TlsStream`s. He cannot read anymore, so he works with what he has: he flips one bit, or he cuts the line. The demos are built with the finished headers in `~/course/code/netkit/include`, and `nk/stream.hpp` and `nk/tls.hpp` are there too. The lab is built with the copies in its own folder, and there you write the security decisions yourself.

```cpp
// The meddler again, but this time the line is sealed. He sits between the two sockets, passes
// bytes on, and tries his tricks on them.
//   sealed_line CERT_DIR            made with tools/make_test_certs.sh
#include <array>
#include <atomic>
#include <cstdint>
#include <exception>
#include <iostream>
#include <memory>
#include <string>
#include <thread>

#include "nk/stream.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nk/tls.hpp"

enum class Trick { None, FlipOneBit, CutTheLine };

// Copies from one socket to the other. The trick is played on the first bytes that arrive after
// `armed` was set, and only there.
void pass_on(int from, int to, Trick trick, const std::atomic<bool>& armed) {
  std::array<std::uint8_t, 4096> buffer;
  try {
    while (const std::size_t count = nk::recv_some(from, buffer)) {
      if (armed && trick == Trick::CutTheLine) break;
      if (armed && trick == Trick::FlipOneBit) buffer[count / 2] ^= 0x01;
      nk::send_all(to, nk::ByteView(buffer).first(count));
    }
  } catch (const std::exception&) {
    // One of the two has gone. Then there is nothing left to pass on.
  }
  ::shutdown(to, SHUT_WR);
}

// This function does not know whether the stream is encrypted, and need not know.
void desk(nk::Stream& stream) {
  std::array<std::uint8_t, 256> buffer;
  while (const std::size_t count = stream.read_some(buffer)) {
    std::cout << "  desk got \"" << nk::to_text(nk::ByteView(buffer).first(count)) << "\"\n";
  }
  std::cout << "  desk: the client said goodbye\n";
}

void play(const std::string& dir, Trick trick) {
  const nk::UniqueFd desk_door = nk::tcp_listen(0);
  const nk::UniqueFd middle_door = nk::tcp_listen(0);
  nk::UniqueFd client_fd = nk::tcp_connect("127.0.0.1", nk::local_port(middle_door.get()));
  const nk::UniqueFd left = nk::tcp_accept(middle_door.get()).fd;
  const nk::UniqueFd right = nk::tcp_connect("127.0.0.1", nk::local_port(desk_door.get()));
  nk::UniqueFd server_fd = nk::tcp_accept(desk_door.get()).fd;

  std::atomic<bool> armed = false;
  std::jthread forward([&] { pass_on(left.get(), right.get(), trick, armed); });
  std::jthread back([&] { pass_on(right.get(), left.get(), Trick::None, armed); });

  std::jthread server([&] {
    try {
      const auto context = nk::TlsContext::server(dir + "/server.pem", dir + "/server.key");
      const auto stream = nk::TlsStream::accept(context, std::move(server_fd));
      stream->write_all(nk::as_bytes("ready"));
      desk(*stream);
    } catch (const std::exception& problem) {
      std::cout << "  desk: " << problem.what() << "\n";
    }
  });

  const auto context = nk::TlsContext::client(dir + "/ca.pem");
  const auto stream = nk::TlsStream::connect(context, std::move(client_fd), "localhost");
  std::array<std::uint8_t, 16> buffer;
  stream->read_some(buffer);   // "ready": the handshake is over on both sides
  armed = true;
  stream->write_all(nk::as_bytes("red off"));
}   // the client says goodbye here, then everybody goes home

int main(int argc, char** argv) {
  if (argc != 2) {
    std::cerr << "usage: sealed_line CERT_DIR\n";
    return 2;
  }
  try {
    std::cout << "The meddler only passes bytes on:\n";
    play(argv[1], Trick::None);
    std::cout << "The meddler flips one bit:\n";
    play(argv[1], Trick::FlipOneBit);
    std::cout << "The meddler cuts the line:\n";
    play(argv[1], Trick::CutTheLine);
  } catch (const std::exception& problem) {
    std::cerr << "sealed_line: " << problem.what() << "\n";
    return 1;
  }
}
```

- `pass_on` copies bytes from one socket to the other. It runs twice, once for each direction, because either side may speak first.
- The tricks start only when `armed` is set, after the handshake. During the handshake they would fail as well.
- `desk` takes a `Stream&`. It contains no trace of TLS.
- The `while` condition uses the promise of the interface: `read_some` returns 0 when the peer closed *properly*.

## Run it

```text
$ ./build/m16/sealed_line /tmp/certs
The meddler only passes bytes on:
  desk got "red off"
  desk: the client said goodbye
The meddler flips one bit:
  desk: TLS read: error:0A000119:SSL routines::decryption failed or bad record mac
The meddler cuts the line:
  desk: TLS read: error:0A000126:SSL routines::unexpected eof while reading
```

One changed bit, and the record does not open. OpenSSL gives you no damaged text, only an error. After it the connection is finished. The counters on both sides no longer fit, and trying to go on would be guessing.

## A goodbye you can trust

Look at the third case. In plain TCP, "the peer closed" is a flag in a packet, and anybody on the path can forge it. Suppose a client sends two lines, `green off` and `alarm on`, and the meddler cuts the line between them. A plain server sees one line and a normal end.

So TLS has its own goodbye, sent encrypted like everything else. It is called `close_notify`. Now there are two kinds of end:

| What happened | `SSL_get_error` says | Our `read_some` |
|---|---|---|
| goodbye received | `SSL_ERROR_ZERO_RETURN` | returns 0 |
| line cut without a goodbye | an error | throws `TlsError` |
| damaged or forged record | an error | throws `TlsError` |
| timeout while reading | `SSL_ERROR_WANT_READ` | throws `EAGAIN`, as in module 07 |

`SSL_get_error(ssl, result)` translates a failure into one of these. Its second argument is what the failed call returned. For `SSL_read_ex` and `SSL_write_ex` that can only be 0, but `SSL_connect` and `SSL_accept` may also return -1. So keep the result in a variable and pass it on, and you never have to remember which is which. `SSL_get_error` also looks into the error queue, so the queue must be empty *before* the failed call: `ERR_clear_error()` comes first.

Only a timeout while *reading* leaves the stream usable. If `write_all` runs out of time, half a record may already be on its way. Our `TlsStream` then counts as broken, and the next `read_some` throws as well. After the other errors, too, nothing more may be sent, not even a goodbye.

> **Common mistake:** Treating every failed read as "the peer has gone, fine". A cut then looks like a normal end, and the meddler decides which half of the message you act on.

## Bytes that poll() cannot see

TLS packs data into **records** of up to 16 KiB. A record can be opened only as a whole. Suppose 1000 bytes arrive in one record and your buffer has room for 300:

| Step | In the socket | Inside OpenSSL | `poll()` says | `has_pending()` |
|---|---|---|---|---|
| record arrives | 1000 + a few | 0 | readable | false |
| `read_some(300)` | 0 | 700 | **nothing** | **true** |
| twice more, 300 each | 0 | 100 | nothing | true |
| `read_some(300)` | 0 | 0 | nothing | false |

If you wait in `poll` after the first read, you wait for bytes that you already have. The rule: read until `has_pending()` is false, and only then wait.

A read never joins two records. If a second one has arrived in the meantime, it stays in the socket until the first is used up, and `poll` does see it. OpenSSL knows the number of bytes that wait inside it: `SSL_pending(ssl)`.

## Guests with a passport

So far the client checks the server, and the server lets everybody in. For a public website that is right. For your LED server it is not. TLS can do the same check in the other direction: the server asks the client for a certificate. This is called **mutual TLS**. Compare it with a password:

| | Password | Client certificate |
|---|---|---|
| What the server stores | something derived from the secret | nothing secret, only the CA |
| What crosses the line | the secret | a signature |
| A stolen server gives away | possibly all users | no client |
| To add a device | tell the server | sign a certificate |

For the server it is a matter of trusting an authority and asking. The call is the one you know, but on a server it takes two flags:

| Flags for `SSL_CTX_set_verify` | A client without a certificate |
|---|---|
| none (the default) | is not asked |
| `SSL_VERIFY_PEER` | is asked, and let in without one |
| `SSL_VERIFY_FAIL_IF_NO_PEER_CERT` alone | is not asked: without the other flag, this one does nothing |
| `SSL_VERIFY_PEER \| SSL_VERIFY_FAIL_IF_NO_PEER_CERT` | is refused |

The second row is a trap. A client with a *bad* certificate is refused, so a quick test looks fine. A client with *none* walks in.

After the handshake, the server can read the client's name from the verified certificate. `peer_common_name()` returns it, for example `sentinel-01`. Knowing who somebody is does not yet decide what they may do. The first is authentication, the second is authorisation, and the second is your program's job.

One surprise in TLS 1.3: the client is finished with the handshake before the server has judged the client's certificate. So `connect` succeeds, and the refusal arrives with the first `read_some`. Don't show the green LED until the server has said something.

> **On the bench:** Let OpenSSL's own tools show the difference. In `/tmp/certs`, start `openssl s_server -accept 4433 -www -cert server.pem -key server.key -CAfile ca.pem -Verify 1 -verify_return_error`. The capital `V` makes the certificate a duty. Then run `curl --cacert ca.pem https://localhost:4433/` with and without `--cert client.pem --key client.key`. Do not leave out `-verify_return_error`. `s_server` is a tool for experiments: without that option it asks for a certificate, but it lets in one from a foreign authority and only reports the error in its own window.

> **Pi 4B limit:** The client's private key lies on an SD card that anybody can take out of the Pi. So give each device its own certificate. If one is stolen, you replace that one, and not the secret of the whole house. But the stolen certificate stays genuine until its last day, and issuing a new one does not change that. Your server also has to refuse its name from now on. So give each new certificate a new name, and don't make them valid for ten years.

## Check yourself

1. The meddler records the encrypted `red on` and sends the same bytes again a minute later. Does the red LED go on?

<details><summary>Answer</summary>No. Each record is sealed with a running number. A repeated record does not fit the number that is due, so it fails like a damaged one. In another connection it fails because the keys are different.</details>

2. A server uses only `SSL_VERIFY_PEER`. You test it with a certificate from a wrong authority, and it is refused. Is the server safe?

<details><summary>Answer</summary>No. Test it with no certificate at all. Without <code>SSL_VERIFY_FAIL_IF_NO_PEER_CERT</code>, that client is let in.</details>

3. Your loop does `poll`, then one `read_some`, then `poll` again. Sometimes a command is carried out only when the next one arrives. Why?

<details><summary>Answer</summary>Both commands were in one record, and the buffer took only a part of it. The rest waits inside OpenSSL. The loop has to go on reading while <code>has_pending()</code> is true.</details>

## Recap

- `Stream` hides whether a connection is encrypted, so protocols are written once.
- End, cut and damage are three different things, and only a real goodbye counts as the end.
- With mutual TLS the server knows each client by name, if it uses both flags.

You have every piece. In the tutorial you put the checks on your LEDs, and in the lab you build the two headers that all later modules stand on.
