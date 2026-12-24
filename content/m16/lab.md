# Lab: stream.hpp and tls.hpp, a lock that cannot be left open

## Goal

You write the security decisions of `nk/stream.hpp` and `nk/tls.hpp`. The OpenSSL machinery around them is given. From module 17 on, everything your device says to the outside goes through these two headers. When they are strict, every later program is strict without thinking about it.

## What you already have

In `m16-tls/lab/starter/`:

| File | State |
|---|---|
| `include/nk/stream.hpp` | the interface is finished; `TcpStream` is TODO 1 |
| `include/nk/tls.hpp` | loading files, the handshake loop, reading and writing are given; TODO 2 to 8 are yours |
| `led_vault.cpp` | finished. An LED server for guests with certificates; it runs on your headers |

Useful things in `tls.hpp` that are given: `detail::throw_tls_error(text)` empties the error queue into a `TlsError`. `detail::is_ip_address(host)` tells an address from a name. `trust(ca_file)`, at the end of `TlsContext`, loads authorities.

Two pieces of the given code go beyond the lessons, and you need not change them. `sigaction` in the constructor asks whether the program has already made its own choice about `SIGPIPE`; if not, the next line ignores the signal, as in `first_tls`. The session name in `require_client_certificate` is explained in the comment next to it.

An unfinished TODO throws. It never connects without its check: a half-built lock stays shut.

## Requirements

**`TcpStream`**

1. `read_some`, `write_all` and `fd` pass the work on to `recv_some`, `send_all` and the socket. Errors, timeouts and the 0 at the end stay as they are in module 07.

**`TlsContext`**

2. No context, client or server, accepts a version older than TLS 1.2.
3. `client(ca_file)` trusts **only** the authorities in `ca_file`. With an empty `ca_file`, it trusts those of the system. In both cases the server's certificate is checked. A missing file is a `TlsError`.
4. `require_client_certificate(ca_file)` trusts the authorities in `ca_file`, asks each client for a certificate, and refuses those that show none or a wrong one.

**`TlsStream`**

5. `connect` throws `TlsError("TLS: bad host name")` if the host name is empty, begins with a dot, or contains a zero byte. It does so before anything is sent.
6. `connect` accepts only a certificate that was issued to `hostname`, which may be a name or an IP address. For a name, and only for a name, it also sends SNI.
7. When an operation fails:
   - a proper goodbye makes `read_some` return 0, every time it is called;
   - a refused certificate gives a `TlsError` that contains the operation (`what`) and the reason in words, such as `hostname mismatch` or `certificate has expired`;
   - every other failure in the `default` branch gives a `TlsError` with `what` and the error queue, and no word about the certificate;
   - after such an error, further calls throw at once with `the connection is broken`. The given code does that when `usable_` is false.
8. `has_pending` is true exactly when OpenSSL holds decrypted bytes that `read_some` would return without waiting.

## Suggested path

Follow the numbers of the TODOs. The name of each test begins with the TODO that it is about. Some need later TODOs as well, because a refusal can be reported only when TODO 6 is done.

| After | Lesson | Tests that pass |
|---|---|---|
| TODO 1, `TcpStream` | 5 | `test_stream` 4/4 |
| TODO 2, the oldest version | 3 | `test_tls` 1/19 |
| TODO 3, `client` | 3 | 2/19 |
| TODO 4, bad names | 3 | 3/19 |
| TODO 5, whom we expect | 3 | 6/19 |
| TODO 6, what went wrong | 3 and 5 | 15/19 |
| TODO 7, `has_pending` | 5 | 16/19 |
| TODO 8, guests | 5 | 19/19, and `test_led_vault` 1/1 |

## Hints

<details><summary>TODO 2: where have I seen this?</summary>

In `first_tls.cpp`, right after `SSL_CTX_new`. Here the context is `ctx_.get()`, and the result is checked: 1 means success.
</details>

<details><summary>TODO 3: the file is loaded, and still every certificate is accepted</summary>

Loading authorities is one thing, insisting on them is another. Look at the table with the five calls in lesson 3.
</details>

<details><summary>TODO 4: how do I find a zero byte?</summary>

`hostname.find('\0') != std::string::npos`. Check `empty()` before you look at `hostname[0]`.
</details>

<details><summary>TODO 5: two branches</summary>

`if (detail::is_ip_address(hostname))` has one call. The `else` branch has three: the flags, the name check, SNI. Lesson 3 has a section about them, "Names that need care". The first parameter of `X509_VERIFY_PARAM_set1_ip_asc` is `::SSL_get0_param(ssl)`. `SSL_set_hostflags` returns nothing. The other three want `hostname.c_str()` and return 1 for success.
</details>

<details><summary>TODO 6: the goodbye</summary>

Read the comment above `run`. It says which value stands for "the peer has closed the connection properly". Leave `usable_` alone in this case.
</details>

<details><summary>TODO 6: the default branch</summary>

Three steps: set `usable_`, fetch the verdict (a `long`), then one of two calls of `detail::throw_tls_error`. That function never returns, so whatever comes after it does not run. Build the text with `what + ": " + …`. You need not add the error queue: `throw_tls_error` appends it in both cases.
</details>

<details><summary>TODO 8: a client without a certificate still gets in</summary>

One flag asks, the other one insists. Join them with `|`.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 16
pi@sentinel:~/course/code $ SAN=1 ./check.sh 16
```

The tests make their own certificates in a temporary directory and delete them afterwards. If they report that `make_test_certs.sh` failed, install `openssl`. If the build cannot find `openssl/ssl.h`, install `libssl-dev` (lesson 1).

## On the bench

`led_vault` is the LED server of module 08 for a dangerous world. It obeys `green on`, `green off`, `yellow on`, `yellow off` and `temp`. To anything else it answers `ERR unknown command` and keeps listening. The red LED belongs to the server: it means that the last visitor was refused.

Use the authority from lesson 2, and give yourself a client certificate:

```text
pi@sentinel:~ $ cd ~/home-ca
$ openssl genpkey -algorithm EC \
    -pkeyopt ec_paramgen_curve:P-256 -out client.key
$ openssl req -new -key client.key -subj "/CN=workbench" \
    -addext "subjectAltName=DNS:workbench" \
    -addext "extendedKeyUsage=clientAuth" -out client.csr
$ openssl x509 -req -in client.csr -days 365 \
    -CA ca.pem -CAkey ca.key \
    -copy_extensions copy -out client.pem
```

Start the server so that the whole home network can reach it:

```text
pi@sentinel:~/course/code $ cmake -S m16-tls -B build/m16
pi@sentinel:~/course/code $ cmake --build build/m16 -j2
$ ./build/m16/lab_led_vault serve ~/home-ca 0.0.0.0 5443
```

In a second window:

```text
$ ./build/m16/lab_led_vault ask ~/home-ca sentinel.local 5443 "green on" "temp"
Hello workbench
OK green on
OK 21.000000 C
```

(Your temperature will differ.) Now be a stranger. Make practice certificates with `./tools/make_test_certs.sh /tmp/certs` and ask with `/tmp/certs` instead of `~/home-ca`. The client refuses the server, the server notes a refusal, and the red LED goes on. Then try `nc 127.0.0.1 5443` and type something: red as well.

No `sudo` is needed. Even here, do not forward the port in your router. One locked door is no reason to put the house on the street.

## Stretch goals

- **Authorisation.** Every guest of `led_vault` may do everything. Give the server a list of names, and let only those on the list switch LEDs. Others may ask for `temp`.
- **Renewal.** Issue a server certificate with `-days 1`. Write down what the client says tomorrow. How would your device learn about it in time?
- **Two authorities.** Put `ca.pem` and `wrong-ca.pem` into one file with `cat`. What does `client()` trust now? When would that be useful?
