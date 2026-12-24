# Lab: http.hpp and json.hpp, a parser that trusts nobody

## Goal

Build the two headers that carry every web conversation in the rest of the course: `nk/http.hpp` and `nk/json.hpp`. The files are long, so the routine parts are given. You write the nine pieces where the decisions are. When they work, a finished server lets you switch the LEDs with `curl` and JSON, with several requests on one connection. Plan about 75 minutes.

## What you already have

In `~/course/code/m15-http-json/lab/starter/`:

| File | State |
|---|---|
| `include/nk/http.hpp` | TODO 1 to 7 |
| `include/nk/json.hpp` | TODO 8 and 9 |
| `bench_api.cpp` | finished; needs both headers |

Given in `http.hpp`: the `Headers` map, `is_token`, `is_printable`, the parser's `feed`, the decoding of chunks, the response parser, `Url::parse` and `http_get`. Given in `json.hpp`: `JsonObject`, and the functions that read one string, number or value.

Read the class `HttpParser` once before you begin. You will use these members:

| Member | Meaning |
|---|---|
| `buffer_`, `position_` | bytes received; everything before `position_` is used up |
| `line_bytes_` | bytes of all lines taken so far in this message |
| `body_`, `body_left_` | the body so far; how many bytes are still missing |

An unfinished TODO throws an exception with its number. When you fill one in, delete its `throw` and the `(void)…;` lines. TODO 3 has two places.

## Requirements

**Writing**

1. `serialize` writes the start line (given), one line `Name: value` per header in the order of the map, then our own `Content-Length`, an empty line and the body. An empty body gets `Content-Length: 0`, in a request as well. All lines end with `\r\n`.
2. `Content-Length` and `Transfer-Encoding` from the caller's headers are skipped, in any spelling of upper and lower case. If `with_body` is false (the given code passes that for the status codes 1xx, 204 and 304), neither `Content-Length` nor the body is written.
3. A header name that is not a token, or a value that is not printable, throws `std::invalid_argument`.

**Reading.** Bad input throws `ParseError` from `next()`. The result never depends on how the bytes were cut.

4. Lines end with `\r\n`. A `\n` without `\r` before it is refused, and so is any other control character except a tab.
5. A start line and headers of more than 16 KiB together are refused, also while no line end is in sight. The tests use 16,000 and 17,000 bytes, not the exact limit.
6. Empty lines before the start line are skipped.
7. The first colon separates name and value. Spaces and tabs around the value are removed; an empty value is allowed. A line without a colon, or with a name that is not a token, is refused.
8. A repeated header becomes a list: `1, 2`. For `Host` and `Content-Length`, the same value again changes nothing, and a different one is refused.
9. `Content-Length` consists of digits only and must fit into a `std::size_t`.
10. A body of up to 1,048,576 bytes is allowed. A larger one is refused as soon as its length is known. The check must also hold when chunks add up, and for lengths close to 2 to the power of 64.
11. A request with a `Transfer-Encoding` header is refused. A request without `Content-Length` has an empty body.

**JSON**

12. `json_escape` follows the table in lesson 5, with lower-case hex digits. Bytes above 127 are copied unchanged.
13. `parse_flat_json` accepts exactly one flat object. `{}` is fine, and space (blank, tab, `\r`, `\n`) is allowed around every piece. A comma before `}`, a key that appears twice, and anything but space after the object are refused.

## Suggested path

The numbers follow the order in which tests turn green. Run `./check.sh 15` after each one and look at `test_http` first.

| After | `test_http` | What works now |
|---|---|---|
| TODO 1, `serialize_message` | 4/21 | writing |
| TODO 2, `take_line` | 4/21 | nothing visible yet; TODO 3 calls it |
| TODO 3, `advance` | 8/21 | unfinished and broken lines |
| TODO 4, `choose_body` | 10/21 | the first complete request |
| TODO 5, `add_header` | 15/21 | headers |
| TODO 6, `parse_size` | 16/21 | bad lengths are refused |
| TODO 7a and 7b, bodies | 21/21 | everything |

Then `json.hpp`: TODO 8 gives 3/8 in `test_json`, TODO 9 gives 8/8. After that, `test_bench_api` passes without further work.

## Hints

<details><summary>TODO 1: how do I walk through the headers?</summary>
<code>for (const auto&amp; [name, value] : headers)</code>. Use <code>continue</code> to skip an entry, and <code>equals_ignore_case</code> to recognise it.
</details>

<details><summary>TODO 2: in which order do I check?</summary>
The order of the letters a) to e). The size comes first, because it must also catch a line that has no end yet. Work out <code>length</code> from <code>end</code> if a <code>'\n'</code> was found, and from <code>buffer_.size()</code> if not. Remember that <code>find</code> counts from 0, not from <code>position_</code>. For c), think of a line that is only <code>'\n'</code>: <code>length</code> is 0, and there is no byte in front that belongs to this line. That is an error too, so ask for it before you look at the byte.
</details>

<details><summary>TODO 3: what does a case look like?</summary>
Compare <code>ChunkEnd</code> and <code>Trailers</code> further down. They take a line in the same way. <code>break</code> leaves the <code>switch</code>, and the outer loop comes round again with the current state.
</details>

<details><summary>TODO 5: trimming the value</summary>
<code>line.find_first_not_of(" \t", colon + 1)</code> is where the value starts. If that is <code>std::string::npos</code>, the value is empty. <code>line.find_last_not_of(" \t")</code> is its last character.
</details>

<details><summary>TODO 5: is this header new?</summary>
See <code>emplace</code> under "Storing headers" in lesson 4. If it is not new, <code>it-&gt;second</code> is the old value, and <code>name</code> decides between the two rules.
</details>

<details><summary>TODO 7a: which comparison?</summary>
<code>body_.size()</code> is never larger than <code>kMaxBody</code>. So <code>kMaxBody - body_.size()</code> is the room that is left, and it cannot wrap round.
</details>

<details><summary>TODO 8: the hex digits</summary>
Convert the character to <code>unsigned char</code> first. Then <code>digits[byte &gt;&gt; 4]</code> and <code>digits[byte &amp; 0x0F]</code>, with <code>digits</code> as <code>"0123456789abcdef"</code>.
</details>

<details><summary>TODO 9: where do I start?</summary>
With <code>list()</code> from lesson 5. The brackets become braces, and each item becomes: key, space, colon, space, value. <code>emplace</code> tells you whether the key is new.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 15
pi@sentinel:~/course/code $ SAN=1 ./check.sh 15
```

When everything passes, the last three lines are the counts of `test_bench_api` (2), `test_http` (21) and `test_json` (8), in this order.

If a test runs for 60 seconds and ends with a timeout, one of your states goes round without using anything up.

## On the bench

Start the finished server. Like `pi_page` it is unprotected plain HTTP: loopback or your home network only.

```text
$ cd ~/course/code/build/m15-http-json-starter-OFF
$ ./lab_bench_api 127.0.0.1 8080 'shelf 3" left'
```

In a second window:

```text
$ curl -X PUT -d '{"on":true}' http://127.0.0.1:8080/api/leds/red
{"led":"red","on":true}
$ curl -X PUT -d '{"on":true,}' http://127.0.0.1:8080/api/leds/red
{"error":"JSON: expected '\"' at position 11"}
$ curl http://127.0.0.1:8080/api/status
```

The red LED is on, and the status shows the odd name with its quotation mark escaped. Then send the lying request from the end of lesson 4. This time you get a 400.

## Stretch goals

- Write a program that calls `http_get` once a second on the Pi's own `/api/status` and lights the yellow LED while it waits.
- Let `/api/status` report how many seconds the server has been running. Why is that more trustworthy on a Pi than the time of day?
