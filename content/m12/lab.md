# Lab: a queue, a crew and a server that shrugs off silence

## Goal

Build the two tools from lessons 3 and 5: `nk/blocking_queue.hpp`, a queue that threads can wait on, and `nk/thread_pool.hpp`, a fixed crew that takes jobs from it. Then use them to repair module 08's LED server, so that a silent client blocks one worker and not the whole device.

## What you already have

- From lesson 3: `std::unique_lock`, `wait` with a condition, `notify_one` and `notify_all`, and the recipe for closing.
- From lesson 4: hold a lock only while you touch the data.
- From lesson 5: how a pool works, and how a job gets hold of a client's descriptor.
- The starter, in `m12-threads/lab/starter`:

| File | Your part | Given |
|---|---|---|
| `include/nk/blocking_queue.hpp` | TODO 1–3 | the members, the constructor, `size` |
| `include/nk/thread_pool.hpp` | TODO 4–7 | the members, the destructor |
| `crew_session.hpp` | TODO 8 | `Desk`, `run_command`, the reading loop |
| `crew_server.cpp` | TODO 9 | `main` |

The server understands two kinds of command: `temp`, and `led COLOUR on` or `led COLOUR off`.

## Requirements

**The queue**

1. `push(value)` waits while the queue is full. It then adds the value at the back and returns `true`. Once the queue is closed it returns `false` and drops the value, also if it was already waiting.
2. `pop()` waits while the queue is empty and open. It returns the oldest value. After `close()` it first hands out everything that is left, and then returns `nullopt` every time.
3. `close()` wakes up every waiting thread, producers and consumers. Calling it twice does no harm.
4. No value is lost or delivered twice, with any number of threads. The queue never holds more than `capacity` values. `pop()` never returns `nullopt` while the queue is open.
5. Values that can only be moved, such as a `unique_ptr`, work too.

**The pool**

6. `ThreadPool(workers, capacity)` starts exactly `workers` threads. They live until `shutdown()`. (Refusing 0 workers is given.) If starting one of the threads fails, the constructor closes the queue and passes the exception on. The tests cannot check this last point.
7. `submit(job)` waits while the queue is full. It returns `false` only after `shutdown()`.
8. `shutdown()` returns only when every accepted job is finished and all threads have ended. A second call does nothing.
9. A job may throw anything. Its worker goes on with the next job. For a `std::exception`, the pool writes `thread pool: job failed: REASON` to `std::cerr`.

**The server**

10. Two workers never use the breadboard at the same time.
11. A silent client occupies one worker. Clients on other workers get their answers at once.
12. When all workers are taken, a new client waits, and gets its answer as soon as a worker is free.
13. Every connection is closed when its conversation ends.

## Suggested path

1. **TODO 1 and 2, `push` and `pop`:** mirror images of each other. Expect 5/8 queue tests.
2. **TODO 3, `close`:** now `test_blocking_queue` passes. Do not start on the pool before it does.
3. **TODO 4, `submit`:** one line.
4. **TODO 5, `shutdown`:** two lines. Their order matters.
5. **TODO 6, `work`:** the loop of one worker.
6. **TODO 7, the constructor:** until this is done, every pool test reports TODO 7. Now `test_thread_pool` passes.
7. **TODO 8, `serve_client`:** lock, ask, unlock, send.
8. **TODO 9, `serve_forever`:** now `test_crew_server` passes.

When you fill in a TODO, delete its `throw` and the `(void)` lines beside it.

## Hints

<details><summary>TODO 1: the condition to wait for</summary>
There are two reasons to stop waiting: there is room, or the queue is closed. Both belong in the lambda, joined with <code>||</code>. After <code>wait</code> returns, look first whether it was the closing.
</details>

<details><summary>TODO 1 and 2: which condition variable?</summary>
<code>push</code> waits on <code>not_full_</code> and notifies <code>not_empty_</code>. <code>pop</code> does the opposite. If a test is "stuck while waiting for a sleeping pop()", a notification is missing on the other side.
</details>

<details><summary>TODO 2: closed, but not empty</summary>
Do not look at <code>closed_</code> after the wait. Look at <code>items_</code>. If it is empty at this point, the queue must be closed, or <code>wait</code> would not have returned.
</details>

<details><summary>TODO 2: getting a value out that cannot be copied</summary>
<code>std::optional&lt;T&gt; value(std::move(items_.front()));</code> and then <code>items_.pop_front();</code>.
</details>

<details><summary>TODO 5: how do I wait for all threads?</summary>
<code>threads_.clear()</code> destroys every <code>std::jthread</code> in the vector, and from lesson 1 you know what the destructor of a <code>jthread</code> does. But first the workers must learn that no more jobs will come.
</details>

<details><summary>TODO 6: the shape of the loop</summary>
<code>while (auto job = jobs_.pop())</code> runs until <code>nullopt</code>. The job inside the optional is called with <code>(*job)()</code>. The <code>try</code> belongs inside the loop. You need two <code>catch</code> blocks: one for <code>const std::exception&amp;</code>, one with <code>...</code> for everything else.
</details>

<details><summary>TODO 7: how does a thread call a member function?</summary>
With a lambda that captures <code>this</code>: <code>threads_.emplace_back([this] { work(); });</code>. For the case that one <code>emplace_back</code> throws, lesson 5 shows the <code>try</code> and <code>catch</code> around the loop, and why the queue must be closed there.
</details>

<details><summary>TODO 8: "(no answer)" in the test with the silent client</summary>
Is the lock still held when you come back to <code>recv_some</code>? Put the <code>lock_guard</code> and the call of <code>run_command</code> into a block of their own.
</details>

<details><summary>TODO 9: what does the lambda capture?</summary>
The descriptor number and <code>idle</code> by value, the desk by reference: <code>[fd, &amp;desk, idle]</code>. The first line of the job makes a <code>UniqueFd</code> from the number, as in lesson 5. If <code>submit</code> returns <code>false</code>, the pool has been shut down and will never run a job again. Let a <code>UniqueFd</code> close the connection, and <code>return</code> from <code>serve_forever</code>, not only from this round. <code>main</code> then ends too. In this lab nobody shuts the pool down early, so you will not see it happen.
</details>

## Test it

```text
pi@sentinel:~/course/code $ ./check.sh 12
pi@sentinel:~/course/code $ SAN=1 ./check.sh 12
```

Thread bugs often look like a program that hangs. The tests therefore give up after 5 seconds and tell you what they were waiting for, such as `stuck for 5 seconds while: waiting for a sleeping pop() to notice …`. Read that sentence first.

`SAN=1` checks memory, not races. Run the tests once more with TSan:

```text
$ cmake -S m12-threads -B build/m12-tsan \
    -DCMAKE_CXX_FLAGS=-fsanitize=thread
$ cmake --build build/m12-tsan -j2
$ ctest --test-dir build/m12-tsan --output-on-failure
```

## On the bench

Start your server with four workers and a time limit of 5 seconds for silent clients:

```text
pi@sentinel:~/course/code $ cmake -S m12-threads -B build/m12
pi@sentinel:~/course/code $ cmake --build build/m12 -j2
$ ./build/m12/lab_crew_server 5121 127.0.0.1 4 5
```

1. In a second window, make three silent clients, then talk as the fourth. (`&` runs a command in the background.)

```text
$ for i in 1 2 3; do sleep 60 | nc 127.0.0.1 5121 & done
$ nc 127.0.0.1 5121
led green on
OK green on
```

Be quick: the limit of 5 seconds holds for you, too.

2. Count the threads with `ps -T -p $(pgrep crew_server)`. `ps` lists processes, `-p` picks one by its number, and `-T` prints a line for each of its threads. Below the header there are five lines: `main` and four workers. Connect more clients; the number stays at five.
3. Now start **four** silent clients and ask `temp` as the fifth. In our run on a PC the answer took 4.4 seconds. That is the limit from lesson 5, and the reason for module 13.

Without the breadboard, put `NK_SIM=1` in front of the server.

## Stretch goals

- Light the yellow LED while all workers are busy. Which mutex do you need?
- Give the queue a function `try_push` that returns `false` at once when the queue is full. The server could then tell the client "busy" and hang up. Do this in a copy; the header must stay as it is for later modules.
- Start the server with 1, 4 and 16 workers and find out how many silent clients each one survives.
