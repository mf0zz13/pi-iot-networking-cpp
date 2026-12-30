# A limit is no cure

**Where we are.** One silent client has blocked your server for as long as it liked (lesson 10). In module 07, lesson 8, you learned to put a limit on silence. So let us do that here. It helps, and every server should have it. But then you meet a visitor against whom it does nothing.

## Please have your money ready

The post office puts up a sign: "Whoever says nothing for five seconds has to step aside." That takes care of the customer who has fallen asleep. It doesn't take care of the one who tells the clerk about his holiday, one sentence every three seconds. He never breaks the rule.

`one_at_a_time` has this sign. It is the second argument, in seconds, and in the code it is one line per visitor:

```cpp
nk::set_io_timeout(visitor.get(), idle);
```

`recv_some` then waits for five seconds at most. After that it throws `EAGAIN`, the inner `catch` prints the reason, and the next visitor gets their turn.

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

**First the silent visitor.** A is the server with five seconds of patience. Leave `nc` alone in C, and run `knock` in B right after it:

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

"Resource temporarily unavailable" is `EAGAIN`, as you know. Nobody had to press Ctrl-C this time. The device has helped itself.

**Now the one with the holiday.** In C, send a short line every three seconds:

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

Nearly fifteen seconds. The server says `has finished`, not `dropped`. Every silence was shorter than five seconds, so the rule was never broken. With more lines it would have been an hour.

## What a limit can do, and what it can't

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

> **On the bench:** Start the server on your breadboard with a limit of 5 seconds, and let the chatty visitor come. Watch the yellow LED. It doesn't go out between the lines. If you only look at the LED, can you tell a chatty visitor from a busy server?

## Check yourself

1. The limit is 5 seconds. In front of you are three silent visitors. How long do you wait at most?

<details><summary>Answer</summary>About 15 seconds. Each of them gets their turn and is dropped after 5.</details>

2. You want to limit the *whole visit* to 30 seconds. Is `set_io_timeout(fd, 30s)` the way?

<details><summary>Answer</summary>No. That limits each single silence to 30 seconds. For the whole visit you need a clock: note the start with <code>steady_clock</code>, and before each <code>recv</code> work out how much time is left.</details>

3. Why does the server set the limit for each visitor, and not once for the listening socket?

<details><summary>Answer</summary>The visitors are the ones who may not be silent. The door may be quiet for hours. With a limit on it, <code>accept4</code> would fail with <code>EAGAIN</code> whenever nobody comes.</details>

## Recap

- A limit drops the silent ones. Every server needs one.
- It measures the pauses, and not the length of the visit. Whoever says a little now and then gets around it.
- The real cure is not to wait for a single visitor at all: modules 12 and 13.

You have all the parts of a good simple server. In the tutorial you put them on the breadboard, and your laptop comes to visit.
