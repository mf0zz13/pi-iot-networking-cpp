# A limit is no cure

**Where we are.** One silent client has blocked your server for as long as it liked (lesson 10). In module 07, lesson 8, you learned to put a limit on silence. So let us do that here. It helps, and every server should have it. But then you meet a visitor against whom it does nothing.

## Please have your money ready

The post office puts up a sign: "Whoever says nothing for five seconds has to step aside." That takes care of the customer who has fallen asleep. It doesn't take care of the one who tells the clerk about his holiday, one sentence every three seconds. He never breaks the rule.

`one_at_a_time` has this sign. It is the second argument, in seconds, and in the code it is one line per visitor:

```cpp
nk::set_io_timeout(visitor.get(), idle);
```

Each `recv` then waits for five seconds at most. If nothing comes, `recv_some` throws `EAGAIN`, the inner `catch` prints the reason, and the next visitor gets their turn. (If a signal interrupts the wait, `recv_some` begins again with the full five seconds. So take the limit for "about five seconds of silence", and not for an exact time.)

> **Key term — idle limit:** the longest silence that a server accepts from a visitor. It measures the time **between** two signs of life. It doesn't measure the length of the visit.

## See it in C++

The program is the one from lesson 10. This is the part that counts, once more:

```cpp
try {
  nk::set_io_timeout(visitor.get(), idle);
  echo(visitor.get());
  std::cout << "  has finished" << std::endl;
} catch (const std::exception& problem) {
  std::cout << "  dropped: " << problem.what() << std::endl;
}
```

- The limit is set on the *conversation*, anew for each visitor. The door has none, because waiting for visitors is its job.
- `echo` doesn't know about the limit. It gets an exception like any other, and passes it on.
- "Whose problem is it?" (lesson 7): the visitor's. So it is caught in here, and the server goes on.

## Run it

**First the silent visitor.** If the server of lesson 10 is still running, stop it with Ctrl-C. It has no limit, and would never drop anybody. In A, start it with five seconds of patience:

```text
pi@sentinel:~/course/code $ NK_SIM=1 ./build/m08/one_at_a_time 5050 5
```

In C, connect with `nc 127.0.0.1 5050`, and leave it alone. In B, run `knock` right after it:

```text
$ ./build/m08/knock 127.0.0.1 5050
connected after 0 ms
sent after 0 ms
answered after 4874 ms
```

The server says why:

```text
pi@sentinel:~/course/code $ NK_SIM=1 ./build/m08/one_at_a_time 5050 5
open
[green] ON
[green] off
[yellow] ON
serving 127.0.0.1:41394
  dropped: recv: Resource temporarily unavailable
[yellow] off
[green] ON
[green] off
[yellow] ON
serving 127.0.0.1:41398
  has finished
```

"Resource temporarily unavailable" is `EAGAIN`, as you know. Nobody had to press Ctrl-C this time. The device has helped itself. (The `nc` in C may not have noticed that it was dropped. Ctrl-C gives you the window back.) B's 3 bytes, `hi` and the newline, had been lying in the kernel all the time, and now `recv` got them at once.

**Now the one with the holiday.** The server stays as it is. In C, send a short line every three seconds:

```text
$ for i in 1 2 3 4 5; do echo $i; sleep 3; done | nc -N 127.0.0.1 5050
```

And knock in B, right after it, at the same server with the same limit of five seconds:

```text
$ ./build/m08/knock 127.0.0.1 5050
connected after 0 ms
sent after 0 ms
answered after 14719 ms
```

Nearly fifteen seconds. The server says `has finished`, not `dropped`. Every three seconds `recv` returned 2 bytes, the digit and the newline, and the next `recv` began to count from 0 again. Every silence was shorter than five seconds, so the rule was never broken. Five lines with three seconds after each make a visit of fifteen seconds. With more lines it would have been an hour.

```visual
file: five-seconds.html
caption: Watch the bar of silence and the length of the visit. Which of the two does the limit look at?
text: At the top is visitor A, who has the desk, with the length of the visit so far. In the middle is the server in recv: the line that arrived last, a bar that shows how long A has been silent, with its end at the limit of 5 seconds, the result of recv, and what the server says. At the bottom is visitor B, who has sent "hi" and waits for the answer. You choose what A does.
  A is silent, step 1: the bar fills up to 5 seconds. recv returns -1 with EAGAIN, and the server says "dropped".
  Step 2: the server serves B. recv returns the 3 bytes of "hi" and its newline, and B gets the answer after 4.9 seconds.
  A line every 3 seconds: at the start, at 0 seconds, the first line has arrived already, a 1. Steps 1 to 4 bring the lines 2 to 5: the bar gets to 3 seconds, then the next line arrives, recv returns 2 bytes, and the silence begins again at 0. In the meantime the visit grows to 3, 6, 9 and 12 seconds.
  Step 5: after 15 seconds A hangs up. recv returns 0, and the server says "has finished".
  Step 6: the server serves B, and B gets the answer after 14.7 seconds.
  The limit looks only at the bar. Nothing looks at the length of the visit. The picture is a simulation of the two runs above. B came a moment after A, so its times are a little shorter than 5 and 15 seconds.
```

## A clock against the chatty one

The option can't measure a visit, but your program can look at a clock. It fixes the end of the visit once. Before every `recv` it works out how much time is left, and makes that the limit:

```cpp
const auto end = std::chrono::steady_clock::now() + 8s;   // once for each visit
while (true) {
  const auto left = std::chrono::ceil<std::chrono::milliseconds>(end - std::chrono::steady_clock::now());
  if (left <= 0ms) throw std::runtime_error("the visit is over");
  nk::set_io_timeout(fd, left);
  const std::size_t count = nk::recv_some(fd, buffer);
  if (count == 0) return;
  nk::send_all(fd, std::span(buffer).first(count));
}
```

- The check stands before `set_io_timeout`, because a limit of 0 means "no limit" there. A visitor whose time is up would get all the time in the world.
- `std::chrono::ceil` rounds up, as for the button in module 03, to whole milliseconds here. So half a millisecond that is left becomes 1, and not 0.

We ran it against a visitor who sends a line every three seconds. It ended after 8019 ms:

| Second | Limit for this `recv` | What happens |
|---|---|---|
| 0 | 8 s | a line, after 3 s |
| 3 | 5 s | a line, after 3 s |
| 6 | 2 s | nothing: `EAGAIN` |

## What this clock doesn't see

The loop looks at the clock before `recv`, and nowhere else. But `send` can wait, too, if the visitor doesn't read (module 07, lesson 10). And every call may use up the full limit, whatever the calls before it have used.

We tried the same loop with a visitor who was silent for six seconds, then sent a lot, and read nothing:

| Second | Call | Takes |
|---|---|---|
| 0 | `recv` | 6.0 s |
| 6.0 | `send` | 8.2 s |
| 14.2 | `send`, for the rest | 8.2 s, then `EAGAIN` |
| 22.4 | | the visit is over |

Each call kept to its limit of 8 seconds, as exactly as the kernel measures it. The visit didn't. (We had made the kernel's buffers small for this, and the one in the program large.) A signal does something similar to `recv_some`: it begins again, with the full limit (module 07, lesson 9).

So the loop is good against visitors who talk too long and read what you send. A limit for the whole visit needs the time that is left before **every** wait. In module 10, lesson 4, you meet a function that works like that. The servers of this module keep to the simple idle limit.

## What a limit can do, and what it can't

"Limit" means the idle limit again, the sign with the five seconds.

| Visitor | With a limit of 5 seconds |
|---|---|
| silent, asleep, cable out | is dropped after 5 seconds |
| ten silent ones in a row | the eleventh waits for 50 seconds |
| says a little now and then | stays as long as it likes |
| an honest person who types slowly | is thrown out |

The last two lines pull in opposite directions. A shorter limit helps the queue and annoys people. A longer one does the reverse. There is no number that is right for both.

> **Common mistake:** Leaving the limit out, because it doesn't solve everything. Without it, a single pulled cable blocks your server for ever (module 07, lesson 8). A limit is the least that a server needs. It isn't enough.

> **Pi 4B limit:** Your device will talk to a server on the internet, to your laptop, and to a button, all at the same time. For that, a counter with one clerk is the wrong plan, whatever the limit says.

There are two better plans, and you build both of them:

| Plan | Idea | Module |
|---|---|---|
| more clerks | each conversation gets a thread of its own, and waiting in one doesn't stop the others | 12 |
| one clerk who never waits at the counter | ask the kernel *who* has something to say, and go only there | 13 |

> **On the bench:** Start the server on your breadboard with a limit of 5 seconds, and let the chatty visitor come. Watch the yellow LED. It doesn't go out between the lines. If you only look at the LED, can you tell a chatty visitor from a busy server? At the end stop the server with Ctrl-C. The tutorial needs the breadboard.

## Check yourself

1. The limit is 5 seconds. In front of you are three silent visitors. How long do you wait at most?

<details><summary>Answer</summary>About 15 seconds. Each of them gets their turn and is dropped after 5.</details>

2. You want to limit the *whole visit* to 30 seconds. Is `set_io_timeout(fd, 30s)` the way?

<details><summary>Answer</summary>No. That limits each single silence to 30 seconds. For the whole visit, fix the end once with <code>steady_clock</code>. Before each wait work out how much time is left, stop if there is none, and otherwise set exactly that as the limit. "Each wait" means every <code>recv</code>, every single <code>send</code>, and every new attempt after a signal. The loop above does it only once in each round.</details>

3. Why does the server set the limit for each visitor, and not once for the listening socket?

<details><summary>Answer</summary>The visitors are the ones who may not be silent. The door may be quiet for hours. With a limit on it, <code>accept4</code> would fail with <code>EAGAIN</code> whenever nobody comes.</details>

## Recap

- A limit drops the silent ones. Every server needs one.
- It measures the pauses, and not the length of the visit. Whoever says a little now and then gets around it. A limit for the whole visit needs a clock, and the time that is left before every single wait.
- The real cure is not to wait for a single visitor at all: modules 12 and 13.

You have all the parts of a good simple server. In the tutorial you put them on the breadboard, and your laptop comes to visit.
