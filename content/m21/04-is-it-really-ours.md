# Is this update really ours?

**Where we are.** After lesson 3, your service cannot write to its own program folder. Good. Yet every device needs new software one day, because a bug turns up after it has shipped. An update means: a file arrives over the network, and from then on it runs. That is exactly what an attacker wants too. In module 16 you learned what hashes and signatures are, inside TLS. Here you use them directly.

## Why TLS is not the answer by itself

TLS proves that you talk to the right server. It protects the road. But updates lie on that server for months, perhaps on rented storage or with a company that copies files around the world. Whoever gets into the server can swap the file, and TLS will deliver the wrong one with perfect encryption.

Think of medicine. A trustworthy courier is good. What you check is the seal that the factory put on the box. The seal holds whoever carried the box and wherever it stood.

> **Key term — code signing:** the maker signs the software once, at the maker's desk. Every device checks the signature before it installs. The road and the storage in between don't have to be trusted.

## Two tools, one chain

A SHA-256 **hash** is a fingerprint of 32 bytes. Change one bit of the file and you get another fingerprint. But anybody can calculate a hash, so a hash next to a file proves nothing. The attacker swaps both.

A **signature** needs a secret. We use **Ed25519**, a signature method with small keys, 32 bytes, and signatures of 64 bytes. There is a pair of keys:

| | Private key | Public key |
|---|---|---|
| Can | make signatures | check signatures |
| Lives | at your desk, never on a device | on every device |
| If stolen | the thief can sign updates for all your devices | nothing happens |

We could sign the program itself. We sign a small text instead, the **manifest**, and the manifest contains the hash of the program:

```text
 update-public.pem   (on the device since the factory)
        |  checks
        v
 manifest.json.sig   64 bytes
        |  covers
        v
 manifest.json       {"version":"1.1.0",
        |             "sha256":"19b0bd46…",
        |  fixes      "url":"http://…/sentinel-1.1.0"}
        v
 sentinel-1.1.0      the program
```

Trust flows from top to bottom. The device can refuse a bad update after a few hundred bytes, before it downloads the program. And the version number is signed together with the hash, which will matter in a moment.

## The order is part of the design

1. Download the manifest and its signature.
2. Check the signature over the bytes **as they arrived**.
3. Only now parse the manifest.
4. Decide whether we want this version.
5. Download the program, compare its hash with the manifest.
6. Install.

Step 2 before step 3 looks fussy. A JSON parser is a few hundred lines that read a stranger's text, and history is full of parsers with holes. After the check, the text is no longer a stranger's. Never check a tidied-up copy either: parse and rebuild the text, and a space may move. The signature covers bytes, not meaning.

## What a signature does not say

| Attack | Does the signature stop it? |
|---|---|
| The program was changed on the way or on the server | yes: the hash no longer fits |
| The attacker writes a manifest | yes: no private key, no signature |
| The attacker offers an **old** manifest of yours | **no**: you did sign it |
| The attacker blocks all updates | no: the device hears nothing |
| Your new version has a bug | no: you signed the bug |
| Your private key is stolen | no: the thief is now you |

Look at the third row. Version 1.0.0 had a hole, and you repaired it in 1.1.0. The attacker still has the files of 1.0.0, with your genuine signature. If a device accepts them, it installs the hole again. This is a **replay**, or here a downgrade. A signature says who and what. It does not say when.

So the device needs a memory. Our rule, which you will build in the lab:

> The device installs a version only if it is **higher than the highest version it has ever run**. The highest version is stored in a file and never goes down.

"Higher than the current one" would nearly do. But think of a rollback: 1.2.0 turns out to be broken, and the device returns to 1.1.0. Compared with the current version, the broken 1.2.0 would be welcome again, at once and for ever. Compared with the highest, it is refused. The repair has to come as 1.2.1. If you ever want old code back, sign it again under a new number.

Numbers must be compared as numbers. As text, `1.10.0` comes before `1.9.0`. And a version has to **be** three numbers, even on a device that has no release yet. A release called `beta` can't be compared with anything, so it would be the last one that the device ever accepts.

What about the rows that stay "no"? Blocked updates can't be noticed by the device, but they can be noticed by you: the device reports its version as telemetry, and you see who is late. Against your own bugs there is the rollback in lesson 5. And the key gets the next section.

> **Pi 4B limit:** Why not put a date into the manifest and refuse old dates? Because the Pi has no battery-backed clock. After a power cut without a network it believes in some past date. A version number needs no clock.

## The private key stays at the desk

Make the key pair on your laptop, in a folder outside the course files:

```text
$ mkdir -p ~/sentinel-keys && chmod 700 ~/sentinel-keys
$ cd ~/sentinel-keys
$ openssl genpkey -algorithm ed25519 -out update-key.pem
$ openssl pkey -in update-key.pem -pubout -out update-public.pem
```

> **Safety:** `update-key.pem` is the most valuable file of the whole project. It never goes onto the device, into a git repository, a chat or a cloud folder. Keep a copy on a USB stick in a drawer: if you lose the key, you can never update your devices again, other than by hand. For real products, add a passphrase with `-aes256`.

You need OpenSSL 3. macOS comes with a different tool under the same name, so there install the real one with a package manager; on Windows, use WSL. If neither is possible, make a **practice** key on the Pi in `~/sentinel-keys`, outside `~/course`. It is good enough to learn with. Treat it as public, and never use it for a device that matters.

## See it in C++

`demos/signed_note.cpp` checks one file:

```cpp
// Is this file really from the owner of the key?   signed_note PUBLIC_KEY FILE SIGNATURE
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ota.hpp"

std::string read_file(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) nk::throw_errno("open " + path);
  return std::string(std::istreambuf_iterator<char>(file), {});
}

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "usage: signed_note PUBLIC_KEY FILE SIGNATURE\n";
    return 2;
  }
  try {
    const std::string key = read_file(argv[1]);
    const std::string data = read_file(argv[2]);
    const std::string signature = read_file(argv[3]);
    std::cout << "SHA-256:   " << nk::sha256_hex(nk::as_bytes(data)) << "\n"
              << "signature: " << signature.size() << " bytes\n";
    const bool ours = nk::verify_ed25519(key, nk::as_bytes(data), nk::as_bytes(signature));
    std::cout << (ours ? "accepted: the owner of the key signed exactly these bytes\n"
                       : "REFUSED: these bytes were not signed with that key\n");
    return ours ? 0 : 1;
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 2;
  }
}
```

- `sha256_hex` returns the hash as 64 hexadecimal digits, two per byte, as the command `sha256sum` prints it.
- `verify_ed25519` has three outcomes. True and false speak about the update. An exception means that the **key** is unusable, which is our own mistake. Report that as "bad signature", and you search for an attacker when you have a wrong path.

Under the hood, OpenSSL does the mathematics. The hash takes one call:

```text
unsigned char digest[EVP_MAX_MD_SIZE];
unsigned int length = 0;
EVP_Digest(data, size, digest, &length, EVP_sha256(), nullptr)
     ->  1 worked, and length is now 32
```

To print a byte as hexadecimal digits, use `std::snprintf` with the format `%02x`. The `02` means: always two digits, with a leading zero if necessary. The array for one byte needs three `char`s, because `snprintf` adds a final zero.

The signature needs a context, the `EVP_MD_CTX` from module 16. Get it from `EVP_MD_CTX_new()`, and let a `unique_ptr` call `EVP_MD_CTX_free` at the end. Then tell it the key, and ask once:

```text
EVP_DigestVerifyInit(context, nullptr, nullptr, nullptr, key)
EVP_DigestVerify(context, signature, size, data, size)
     ->  1 correct      0 wrong      negative: error
```

In module 16 the third argument of the first call was `EVP_sha256()`. For Ed25519 it is null, because the method does its own hashing. Watch the results: a negative number counts as true in C++. Compare with `== 1`, or an internal error of the library may open the door.

## Run it

Where the key is, sign a note. `-rawin` means "here is the text itself, not a hash of it":

```text
$ echo '{"version":"1.1.0"}' > note
$ openssl pkeyutl -sign -rawin -inkey update-key.pem -in note -out note.sig
```

Copy `note`, `note.sig` and `update-public.pem` to the Pi's `/tmp`, but not the key:

```text
pi@sentinel:/tmp $ B=~/course/code/build/m21
pi@sentinel:/tmp $ $B/signed_note update-public.pem note note.sig
SHA-256:   0b561fd56d375b2c3cce7b5ce73605d405291ce2cbb1ac016945384fc5ea68e5
signature: 64 bytes
accepted: the owner of the key signed exactly these bytes
pi@sentinel:/tmp $ sed -i s/1.1.0/9.1.0/ note
pi@sentinel:/tmp $ $B/signed_note update-public.pem note note.sig
SHA-256:   a2077fcd755b7e796ad3e2cd83fbad4903fe3d42ea615f7b55d00dea9ca3bb7f
signature: 64 bytes
REFUSED: these bytes were not signed with that key
```

One character changed, and the whole hash is a different one. Your first hash is the same as here, because it depends on the text alone. Now give it a wrong key file on purpose:

```text
pi@sentinel:/tmp $ $B/signed_note note note note.sig
SHA-256:   a2077fcd755b7e796ad3e2cd83fbad4903fe3d42ea615f7b55d00dea9ca3bb7f
signature: 64 bytes
not an Ed25519 public key in PEM format
```

> **On the bench:** Compare your function with the tool: `sha256sum note` must print the same 64 digits.

## Check yourself

1. A website offers a program and its SHA-256 on the same page. What does the hash protect you from?

<details><summary>Answer</summary>From a damaged download. Not from an attacker who controls the page: they replace the program and the hash together.</details>

2. The current release is 1.4.0, the highest ever run is 1.5.0. A correctly signed 1.5.0 is offered. What does our device do?

<details><summary>Answer</summary>It refuses. 1.5.0 is not higher than 1.5.0. The device has been there and came back, so 1.5.0 was probably rolled back for a reason.</details>

3. Why does the signature not need to travel over TLS?

<details><summary>Answer</summary>Any change to the manifest, the signature or the program makes a check fail. TLS would hide from others what you download, and which version you run. That is worth having, but it is another question.</details>

## Recap

- The private key signs at your desk, the public key checks on the device. The signature covers the manifest, and the hash in it covers the program.
- Check first, parse afterwards, and only the result 1 means correct.
- A signature has no date. Old releases are refused by the highest version the device has ever run.

We know that the new program is ours. Now it has to replace the old one, on a device that may lose power at any moment.
