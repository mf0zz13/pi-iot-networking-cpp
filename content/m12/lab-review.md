# Lab walkthrough: the queue, the pool and the crew server

If `./check.sh 12` passes, also with `SAN=1` and with TSan, your version is right. Compare the decisions. The complete solution is in `m12-threads/lab/solution`, and we go through it in TODO order.

## The queue's members

These were given, and everything else follows from them:

```cpp
 private:
  const std::size_t capacity_;
  mutable std::mutex mutex_;             // guards the two members below
  std::deque<T> items_;
  bool closed_ = false;
  std::condition_variable not_empty_;    // consumers sleep here
  std::condition_variable not_full_;     // producers sleep here
```

A `std::deque` is like a vector, but it is also quick at the front. There are two condition variables, so there are two bells. A `push` rings only for consumers and a `pop` only for producers. The mailbox in lesson 3 had one bell and had to wake everybody each time.

## TODO 1: push

```cpp
  bool push(T value) {
    std::unique_lock lock(mutex_);
    // wait() releases the mutex while it sleeps. It can also wake up for no reason at all (a
    // "spurious wakeup"), so the condition is checked again after every wakeup.
    not_full_.wait(lock, [this] { return closed_ || items_.size() < capacity_; });
    if (closed_) return false;
    items_.push_back(std::move(value));
    lock.unlock();            // so that the thread we wake up does not have to wait for us
    not_empty_.notify_one();
    return true;
  }
```

After the wait, two situations are possible, and the `if` tells them apart. It looks at `closed_` first, because a closed queue may also have room.

`notify_one` is enough: one new value can keep one consumer busy. The `unlock()` before it is a refinement. With it, the consumer does not wake up only to find the mutex taken. Without it your version is just as correct.

**A wrong version people write:** no `notify_one`, because "the consumer checks the condition anyway". It checks when it wakes up, and nobody wakes it:

```text
  FAIL  pop waits while the queue is empty, and push wakes it up
        stuck for 5 seconds while: waiting for a sleeping pop() to
        notice that push() added a value (does push notify the
        consumers?)
```

## TODO 2: pop

```cpp
  std::optional<T> pop() {
    std::unique_lock lock(mutex_);
    not_empty_.wait(lock, [this] { return closed_ || !items_.empty(); });
    if (items_.empty()) return std::nullopt;
    std::optional<T> value(std::move(items_.front()));
    items_.pop_front();
    lock.unlock();
    not_full_.notify_one();
    return value;
  }
```

It is the mirror image of `push`, except for the `if`. It asks about `items_`, not about `closed_`. If something is left, it is handed out, closed or not. Only "nothing left" means the end.

**Wrong version 1:** `if (closed_) return std::nullopt;`. The work still in the queue is lost:

```text
  FAIL  after close: push is refused, pop empties the queue ...
        queue.pop().value_or(-1) was -1, expected 1
  FAIL  4 producers and 3 consumers: nothing is lost, ...
        count.load() was 7999, expected 8000
```

One of 8000 is missing. In a product, that is the reading that nobody can explain.

**Wrong version 2:** an `if` around the wait, without a condition:

```cpp
    if (!closed_ && items_.empty()) not_empty_.wait(lock);
```

This passes seven of the eight tests. The last one has several consumers that snatch values from each other:

```text
        pop() gave nullopt although the queue was still open: after
        a wakeup, check again whether there really is a value
```

In a pool, this would mean that a worker goes home early. Later another one does, and at some point nobody is left.

## TODO 3: close

```cpp
  void close() {
    {
      std::lock_guard lock(mutex_);
      closed_ = true;
    }
    not_empty_.notify_all();
    not_full_.notify_all();
  }
```

`closed_` is changed under the lock, although it is a single `bool`. Without the lock, a consumer could check the condition, find it false, and miss the notification just before it falls asleep. An atomic flag would not close this gap either. So the rule is: whatever a `wait` condition looks at is changed under the mutex.

**A wrong version people write:** `notify_one`. With three sleeping consumers, one leaves and two sleep for ever. The test names the place: `does close wake up all of them, on both condition variables?`

## TODO 4 and 5: submit and shutdown

```cpp
  bool submit(std::function<void()> job) { return jobs_.push(std::move(job)); }
```

```cpp
  void shutdown() {
    jobs_.close();
    threads_.clear();   // the destructor of std::jthread joins, so this waits for all of them
  }
```

That these are so short is the reward for a good queue. "Waits when full", "refused after the end" and "finish what was accepted" are all decided there.

In `shutdown` the order is everything. `close` tells the workers that no more jobs will come, and `clear` waits for them. Later calls find a closed queue and an empty vector, so nothing happens.

**A wrong version people write:** `threads_.clear()` alone, or in front of `close()`. The workers sleep in `pop()`, and `clear` waits for them. That is a deadlock without a second mutex:

```text
        stuck for 5 seconds while: shutdown() while all workers
        sleep (does it close the queue first?)
```

## TODO 6: work

```cpp
  void work() {
    while (auto job = jobs_.pop()) {
      // An exception that leaves a thread ends the whole program. One bad job must not do that.
      try {
        (*job)();
      } catch (const std::exception& e) {
        std::cerr << "thread pool: job failed: " << e.what() << '\n';
      } catch (...) {
        std::cerr << "thread pool: job failed\n";
      }
    }
  }
```

One worker's whole life fits into this loop. The mutex is not held while the job runs, because `pop` has already returned. If it were held, the workers would take turns, and the pool would be as good as one thread.

`catch (...)` matters because C++ can throw anything, even the number 42. The test does that. Without the `try`, the first bad job takes the program with it:

```text
  FAIL  an exception left a thread, and that ends the whole program.
        Does ThreadPool::work() catch everything that a job can
        throw?
```

If the `try` is outside the loop, the program survives, but the worker leaves the loop after its first bad job.

## TODO 7: the constructor

```cpp
  ThreadPool(std::size_t workers, std::size_t capacity) : jobs_(capacity) {
    if (workers == 0) throw std::invalid_argument("ThreadPool: needs at least one worker");
    try {
      for (std::size_t i = 0; i < workers; ++i) {
        threads_.emplace_back([this] { work(); });
      }
    } catch (...) {
      jobs_.close();   // the system is out of threads: let those already running finish
      throw;
    }
  }
```

Look at the `catch`, which lesson 5 prepared. If the third of four threads cannot start, the first two are already asleep in `pop()`. The pool was never completely built, so `~ThreadPool` and its `shutdown()` do not run. When the exception leaves the constructor, the vector is destroyed and waits for them. Without `close()` it would wait for ever. This case is hard to test, so you have to think of it.

The order of the members is part of the design too:

```cpp
  BlockingQueue<std::function<void()>> jobs_;
  std::vector<std::jthread> threads_;
```

Members are destroyed from last to first. The threads go before the queue they use. Because the workers hold a `this` pointer, the pool can be neither copied nor moved.

## TODO 8: serve_client

```cpp
    while (const std::optional<std::string> line = lines.next()) {
      std::string reply;
      {
        std::lock_guard lock(desk.mutex);
        reply = run_command(*line, desk.bench);
      }   // unlocked before we send: a client that does not read must not block the others
      nk::send_all(fd, nk::as_bytes(reply + "\n"));
    }
```

`run_command` was given with the comment "the caller must hold the desk's mutex". If the sensor throws, `lock_guard` unlocks on the way out, the exception ends this conversation, and the pool reports it.

**Wrong version 1:** no lock. The LEDs seem to work, and so does the sensor, most of the time. The test uses a sensor that notices visitors at the same time:

```text
        two threads read the sensor at the same time: hold
        desk.mutex while run_command() runs
```

**Wrong version 2:** one `lock_guard` at the top of `serve_client`. No race, and four workers. But the first silent client holds the desk while it says nothing, and module 08 is back:

```text
  FAIL  a silent client does not block the others
        polite.ask("led green on") was (no answer), expected
        OK green on
```

## TODO 9: serve_forever

```cpp
    nk::Accepted client = nk::tcp_accept(listener);
    // std::function must be able to copy its job, and a UniqueFd cannot be copied. So the bare
    // number travels, and the job's first line puts it back into an owner.
    const int fd = client.fd.release();
    const bool accepted = pool.submit([fd, &desk, idle] {
      const nk::UniqueFd owner(fd);
      serve_client(owner.get(), desk, idle);
    });
    if (!accepted) {
      const nk::UniqueFd owner(fd);   // the job will never run, so close the connection here
      return;
    }
```

**A wrong version people write:** `client.fd.get()` instead of `release()`. The number is right, but `client` is destroyed at the end of the loop's body and closes it. The client sees `(closed)`. Worse, the kernel may give the same number to the next client, and two workers talk on one line.

**Another one:** no `owner` in the job. Everything works, and every client leaves one descriptor behind. The test counts them: `after 31 clients have left, the server still has 37 descriptors open`.

`submit` refuses only after a shutdown. No later job would run either, so the loop ends with `return`; a `continue` would accept client after client and hang up on each.

There is no `try` here any more. In module 08 it kept one bad client from ending the server. Now the pool's worker does that. A dropped client shows up as `thread pool: job failed: recv: Resource temporarily unavailable`.

In `main`, `desk` is declared before `pool`, so the workers are gone before the breadboard is.

## Where this goes next

`BlockingQueue` is the tool for handing data from one thread to another whenever every item counts. `ThreadPool` is the place for work that takes long and would hold up something else.

For many network clients, neither is the final answer. Four silent clients still stop this server for as long as the time limit allows. More workers only move the number. Module 13 turns the question round. Until now a thread asks one client, "have you got something?", and waits. What if a single thread could ask the kernel, "which of my hundred clients has something?" Then nobody has to wait for anyone in particular. A single thread also touches the breadboard alone, and needs no mutex.
