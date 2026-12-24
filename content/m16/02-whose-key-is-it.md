# Whose key is it? Certificates and authorities

**Where we are.** In lesson 1 the client could agree on a secret with anybody, and that was the problem: a public key does not say whose it is. Your tools are a hash, a key pair and a signature. In this lesson they become a certificate, and you become a certificate authority.

## A stranger with a passport

A stranger says "I am Ada". You cannot check that. If the stranger shows a passport, you can. You don't know Ada, but you know the office that issues passports, and you know what a genuine one looks like. Your trust in the office becomes trust in the stranger's name.

A certificate works the same way. Somebody whom both sides trust signs this sentence: "The name `sentinel.local` belongs to this public key." That somebody is called a certificate authority.

> **Key term — certificate authority (CA):** somebody who signs certificates. A client that trusts a CA believes the statements which that CA has signed.

## See it in C++

`demos/mini_ca.cpp` builds the idea without any of the formats around it. An authority signs one sentence, and a thief tries to use it:

```cpp
// The idea of a certificate in one page: an authority signs the sentence "this name has this key".
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/x509.h>

#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>

#include "nk/bytes.hpp"

// OpenSSL is a C library. Everything it creates has its own free function, and nothing calls it
// for us. As the deleter of a unique_ptr it runs by itself.
struct Free {
  void operator()(EVP_PKEY* key) const { ::EVP_PKEY_free(key); }
  void operator()(EVP_MD_CTX* context) const { ::EVP_MD_CTX_free(context); }
};
using Key = std::unique_ptr<EVP_PKEY, Free>;
using Digest = std::unique_ptr<EVP_MD_CTX, Free>;

void must(int result, const char* what) {
  if (result != 1) throw std::runtime_error(what);
}

Key new_key_pair() {
  Key key(::EVP_EC_gen("P-256"));   // the private half and the public half together
  if (!key) throw std::runtime_error("EVP_EC_gen");
  return key;
}

// The public half as text. This part may be shown to everybody.
std::string public_half(const Key& key) {
  unsigned char* bytes = nullptr;
  const int length = ::i2d_PUBKEY(key.get(), &bytes);   // allocates
  if (length <= 0) throw std::runtime_error("i2d_PUBKEY");
  std::string text;
  for (int i = 0; i < length; ++i) {
    text += "0123456789abcdef"[bytes[i] >> 4];
    text += "0123456789abcdef"[bytes[i] & 0x0F];
  }
  ::OPENSSL_free(bytes);
  return text;
}

// Needs the private half: only the owner of the key can do this.
nk::Bytes sign(const Key& key, const std::string& text) {
  const nk::ByteView data = nk::as_bytes(text);
  const Digest digest(::EVP_MD_CTX_new());
  must(::EVP_DigestSignInit(digest.get(), nullptr, ::EVP_sha256(), nullptr, key.get()), "init");
  std::size_t size = 0;
  must(::EVP_DigestSign(digest.get(), nullptr, &size, data.data(), data.size()), "size");
  nk::Bytes signature(size);
  must(::EVP_DigestSign(digest.get(), signature.data(), &size, data.data(), data.size()), "sign");
  signature.resize(size);
  return signature;
}

// Uses only the public half: everybody can do this.
bool is_genuine(const Key& key, const std::string& text, const nk::Bytes& signature) {
  const nk::ByteView data = nk::as_bytes(text);
  const Digest digest(::EVP_MD_CTX_new());
  must(::EVP_DigestVerifyInit(digest.get(), nullptr, ::EVP_sha256(), nullptr, key.get()), "init");
  const int result = ::EVP_DigestVerify(digest.get(), signature.data(), signature.size(),
                                        data.data(), data.size());
  ::ERR_clear_error();   // "does not match" may leave a note in OpenSSL's error queue
  return result == 1;
}

int main() {
  try {
    const Key authority = new_key_pair();
    const Key server = new_key_pair();
    const Key thief = new_key_pair();

    const std::string sentence = "name=sentinel.local key=" + public_half(server);
    const nk::Bytes signature = sign(authority, sentence);
    std::cout << "sentence:  " << sentence.substr(0, 48) << "...\n";
    std::cout << "signature: " << signature.size() << " bytes\n\n";

    const auto check = [&](const char* what, const std::string& text, const nk::Bytes& seal) {
      std::cout << what << (is_genuine(authority, text, seal) ? "genuine" : "REFUSED") << "\n";
    };
    check("as the authority signed it:       ", sentence, signature);

    const std::string other_key = "name=sentinel.local key=" + public_half(thief);
    check("the thief puts in his own key:    ", other_key, signature);
    check("... and signs that himself:       ", other_key, sign(thief, other_key));

    std::string other_name = sentence;
    other_name[5] = 'S';
    check("one letter of the name changed:   ", other_name, signature);
  } catch (const std::exception& problem) {
    std::cerr << "mini_ca: " << problem.what() << "\n";
    return 1;
  }
}
```

Look at the C++ first, because you will need the pattern in every program of this module.

- OpenSSL is a C library. It hands out raw pointers, and each type has its own free function: `EVP_PKEY_free`, `EVP_MD_CTX_free`. You are back in the world before module 02.
- `struct Free` is a **custom deleter**. A `unique_ptr` normally calls `delete`. If you give it a second type, it calls an object of that type instead. Which `operator()` runs depends on the pointer's type. After that, no return and no exception can leak an OpenSSL object.
- `EVP_EC_gen("P-256")` makes an elliptic-curve key pair. P-256 is the name of the curve, a common choice: the keys are short, and the Pi creates one in an instant.
- OpenSSL functions that can fail return 1 for success. Not 0, and not "anything true": some return negative numbers for errors. So compare with 1. (Two exceptions: functions that create an object return a pointer, and a few that only store a setting return nothing, `void`. If you compare a `void` call with 1, the compiler refuses.)
- `EVP_DigestSign` is called twice. The first call, with `nullptr`, only asks how much room the signature can need.

And now the idea:

- `sign` hashes the text with SHA-256 and signs the hash with the private half.
- `is_genuine` needs only the public half. That is the whole point: everybody can check, one can sign.

> **Coming from C#:** a deleter plays the part of `Dispose()`, but nobody has to write `using`. The type of the pointer decides, once, how the object is released.

## Run it

```text
$ ./build/m16/mini_ca
sentence:  name=sentinel.local key=3059301306072a8648ce3d02...
signature: 71 bytes

as the authority signed it:       genuine
the thief puts in his own key:    REFUSED
... and signs that himself:       REFUSED
one letter of the name changed:   REFUSED
```

The keys are new in every run, so your signature may be a byte longer or shorter. Read the four results as a proof:

- The thief cannot replace the key, because the signature no longer fits.
- He can sign his own sentence, but not with the authority's key.
- He may copy the genuine certificate as it is, for it is public. That does not help him: he lacks the private key that belongs to it, and in the handshake (lesson 3) he would have to use it.

## What is in a real certificate

The real format is called X.509, and it holds more than one sentence:

| Field | Question that it answers |
|---|---|
| Subject Alternative Name (SAN) | for which names and IP addresses is it valid? |
| public key | which key belongs to them? |
| not before, not after | from when until when? |
| issuer | which authority signed it? |
| CA: true or false | may its owner sign further certificates? |
| extended key usage | for servers, for clients, or both? |
| signature | did the issuer really say all this? |

Names and addresses are different entries in the SAN: `DNS:sentinel.local`, but `IP:192.168.1.20`. An address that somebody wrote as `DNS:192.168.1.20` fits nobody.

A name may begin with a wildcard. `DNS:*.example.com` fits `www.example.com` and `mail.example.com`, but not `a.b.example.com`: the star stands for one part between dots.

The **common name** (CN) in the subject is older than the SAN. Today, clients check the SAN for host names. We use the CN only for reading and for logs.

> **Key term — PEM:** a text format for keys and certificates. The bytes are written as letters and digits between a `-----BEGIN …-----` line and an `-----END …-----` line.

## Chains

The authorities that browsers trust keep their most important key offline, in a safe. With it they sign certificates for **intermediate** authorities, and those sign the certificates of the servers. The client follows the signatures upwards until it reaches a **root** that it already has:

```text
 root CA            already on your Pi
    |  signed
    v
 intermediate CA    sent by the server
    |  signed
    v
 example.com        sent by the server
```

Such a sequence is a **chain**. The root is trusted because it was there before the conversation began, not because it signed itself. On the Pi, the public roots are in `/etc/ssl/certs`. The package `ca-certificates` brings them and keeps them up to date.

A server has to send the intermediate certificates along. If it forgets them, your client reports the same error as for an unknown authority.

## Your own authority

No public CA will sign the name `sentinel.local`, because nobody owns it. But you don't need the world's trust. Your devices must trust *you*. So make your own CA, at home, with four small steps:

```text
pi@sentinel:~ $ mkdir -p ~/home-ca && cd ~/home-ca
$ openssl genpkey -algorithm EC \
    -pkeyopt ec_paramgen_curve:P-256 -out ca.key
$ openssl req -x509 -new -key ca.key -days 3650 \
    -subj "/CN=Home CA" \
    -addext "keyUsage=critical,keyCertSign,cRLSign" \
    -out ca.pem
```

`ca.key` is the CA's private key. `ca.pem` is its certificate, signed by itself. Now a key and a certificate for the server:

```text
$ openssl genpkey -algorithm EC \
    -pkeyopt ec_paramgen_curve:P-256 -out server.key
$ NAMES="DNS:sentinel.local,DNS:localhost,IP:127.0.0.1"
$ openssl req -new -key server.key \
    -subj "/CN=sentinel.local" \
    -addext "subjectAltName=$NAMES" \
    -addext "extendedKeyUsage=serverAuth" \
    -out server.csr
$ openssl x509 -req -in server.csr -days 365 \
    -CA ca.pem -CAkey ca.key \
    -copy_extensions copy -out server.pem
```

The `.csr` file is the application form: it says which name and which key should be certified. The last command is the authority's signature. Check the result with the authority's eyes:

```text
$ openssl verify -CAfile ca.pem \
    -verify_hostname sentinel.local server.pem
server.pem: OK
$ openssl x509 -in server.pem -noout -ext subjectAltName
X509v3 Subject Alternative Name:
    DNS:sentinel.local, DNS:localhost, IP Address:127.0.0.1
```

`-copy_extensions copy` signs whatever the form asks for. That is fine here, because you wrote the form yourself. An authority that takes forms from others must read them first.

| File | Who may have it |
|---|---|
| `ca.key` | only you. Whoever has it can be any device in your home |
| `ca.pem` | everybody who should trust your devices |
| `server.key` | only this one server |
| `server.pem` | everybody. The server shows it to each visitor |

> **Safety:** `ca.key` does not belong on the device in the long run. A stolen Pi, or a copy of its SD card, would then give away all your devices. Move it to a computer that you lock up, and bring it out only to sign. Never commit a `.key` file to Git.

## Certificates for practice

For the demos and tests you need broken certificates as well as good ones. A script makes a set of them:

```text
pi@sentinel:~/course/code $ ./tools/make_test_certs.sh /tmp/certs
certificates written to /tmp/certs
```

| File | What it is |
|---|---|
| `ca.pem` | the practice authority |
| `server.pem` | good: `localhost` and `127.0.0.1` |
| `client.pem` | good, for a client: `sentinel-01` |
| `wrong-ca.pem` | an authority that signed none of the others |
| `expired.pem` | right name, right authority, ended in 2020 |
| `wronghost.pem` | right authority, issued to `wrong.example` |

They are made fresh whenever you need them, and `/tmp` forgets them. The course repository contains no private key, and neither should yours.

> **On the bench:** Look at the roots that your Pi trusts today: `ls /etc/ssl/certs/*.pem | wc -l`. Each of them can vouch for any name on the internet. When your device talks only to your own server, trusting your one `ca.pem` and nobody else is the stricter choice.

## Check yourself

1. A thief copies `server.pem` from your Pi. What can he do with it?

<details><summary>Answer</summary>Nothing useful. The certificate is public, and the server shows it to everybody. Without <code>server.key</code> he cannot prove that it is his.</details>

2. Why does your client believe the root certificate, although it is signed only by itself?

<details><summary>Answer</summary>Because you put it there beforehand, with <code>ca.pem</code> or with the package <code>ca-certificates</code>. The trust comes from how it got onto the machine, not from its signature.</details>

3. `server.pem` has the names `sentinel.local`, `localhost` and `127.0.0.1`. The Pi has the address 192.168.1.20. Does the certificate fit a client that connects to `192.168.1.20`?

<details><summary>Answer</summary>No. That address is not in the SAN. The client must use one of the three names, or you issue a certificate that includes the address.</details>

## Recap

- A certificate is a signed statement: this name owns this public key, from this day until that one.
- Trust starts at a root that was on the device before the conversation began.
- A `unique_ptr` with a custom deleter gives C objects the same safety as your own classes.

You have a certificate, and you can check a signature. Next, both sides do this live, in the first milliseconds of a connection.
