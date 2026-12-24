# Lab walkthrough: the loop, the connection, the lamp

If `./check.sh 13` passes with and without `SAN=1`, your version is right, whatever it looks like. Compare the decisions. The reference solution is in `m13-epoll/lab/solution/`.

There is one question behind every TODO in this lab: *what may have changed while I was not looking?*

## TODO 1: set_nonblocking

```cpp
  // Read the flags first and add one bit. Setting O_NONBLOCK alone would erase the others.
  const int flags = ::fcntl(fd, F_GETFL);
  if (flags < 0 || ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) throw_errno("fcntl O_NONBLOCK");
```

**A wrong version people write:** only the second call, with `O_NONBLOCK` alone. It works on a fresh socket, which has no other flags worth keeping. The test uses a pipe with `O_APPEND`:

```text
  FAIL  TODO 1: set_nonblocking adds O_NONBLOCK and keeps the other flags
        O_APPEND was set before and is gone now: add your bit to the old flags
```

## TODO 2: read_nonblocking

```cpp
  while (true) {
    const ssize_t n = ::read(fd, buffer.data(), buffer.size());
    if (n > 0) return {IoStatus::Ok, static_cast<std::size_t>(n)};
    if (n == 0) return {IoStatus::Closed, 0};
    if (errno != EINTR) return detail::io_failure("read");
  }
```

It looks like a loop, but it goes round again only after `EINTR`. One call, one answer.

`io_failure` makes the important distinction. `EAGAIN` is "nothing now". `ECONNRESET` and its relatives are "the client is gone", an ordinary event for a server. Anything else, such as `EBADF`, is a bug of ours and becomes an exception, because we want to hear about it.

**A wrong version people write:** everything that is not positive becomes `Closed`. The first test says `reading an empty, open socket should give WouldBlock`. In a real server, every client would be thrown out at its first pause.

## TODO 3: EventLoop::remove

```cpp
    const auto it = entries_.find(fd);
    if (it == entries_.end()) return;
    ::epoll_ctl(epoll_.get(), EPOLL_CTL_DEL, fd, nullptr);
    // Take the handler out of the map first, let it be destroyed last: its destructor may
    // run code that calls remove() for another descriptor.
    const std::shared_ptr<Handler> keep = std::move(it->second.handler);
    entries_.erase(it);
```

The two lines with `keep` deserve a closer look. When the handler is destroyed, its captures are destroyed too: perhaps a `Connection`, with handlers of its own, and so on. Some destructor on that path may call `remove()` again. If that happened *inside* `erase()`, the table would be changed while it is being changed. So the handler moves into a local variable, the table is put in order, and at the closing brace the handler goes.

To be honest about it: the tests do not catch it if you leave `keep` out. With the standard library on the Pi, a nested `erase` happens to go well. It is not promised, so we do not rely on it.

**A wrong version people write:** the entry is erased, but `EPOLL_CTL_DEL` is missing. The descriptor stays on the kernel's list. The tests report `epoll_ctl: File exists` when the same descriptor is added again.

## TODO 4: run_once

```cpp
      const std::uint64_t key = ready[static_cast<std::size_t>(i)].data.u64;
      const auto it = entries_.find(static_cast<int>(key & 0xFFFFFFFF));
      // `ready` is a snapshot, and an earlier handler in this very loop may have changed the
      // world: removed this descriptor, or even closed it and opened another one that got the
      // same number. The generation tells the old registration from the new one.
      if (it == entries_.end() || it->second.generation != key >> 32) continue;
      // Hold on to the handler while it runs, because it may remove itself.
      const std::shared_ptr<Handler> handler = it->second.handler;
      (*handler)(ready[static_cast<std::size_t>(i)].events);
      handled = true;
```

All three traps of lesson 3, in three lines:

| Trap | Line |
|---|---|
| somebody has left | `it == entries_.end()` |
| the number has a new owner | `it->second.generation != key >> 32` |
| the handler removes itself | the local `shared_ptr` |

**Wrong version 1:** `(*it->second.handler)(…)`, without the local share. The test that removes itself ends in a segmentation fault, and AddressSanitizer says `heap-use-after-free`. After a crash the remaining checks do not run, so `check.sh` shows no count for this program.

**Wrong version 2:** no comparison of generations. Six of seven checks pass:

```text
  FAIL  TODO 4: a reused descriptor number does not get the event of its predecessor
        a brand-new, silent descriptor got an old event: compare the generation in the key
```

The test forces what chance does once in a thousand hours: it closes a descriptor that is still in the snapshot and immediately opens a new one.

## TODO 5: Connection::create

```cpp
    loop.add(connection->fd(), connection->interest_,
             [connection](std::uint32_t events) { connection->handle(events); });
    return connection;
```

Three lines, and the first word in the brackets decides about life and death. `connection` is a `shared_ptr`, captured by value, so the handler in the loop owns a share. The function is a member of the class, which is why it may call the private `handle()`.

**A wrong version people write:** capturing `connection.get()`, because "a pointer is enough". If the caller drops the returned pointer, the object dies when `create` returns. The first event then hits freed memory. This is `vanishing_client` again.

## TODO 6: close

```cpp
    if (state_ == State::Closed) return;
    state_ = State::Closed;
    // remove() destroys the handler, and with it perhaps the last shared_ptr to this object.
    // This one keeps us alive to the end of the function.
    const auto self = shared_from_this();
    loop_.remove(fd_.get());
    output_.clear();
    if (on_close_) on_close_(*this);
    fd_.reset();
```

These are the six steps from lesson 6, and the order carries the meaning:

1. **State first.** `on_close` may call `close()` again. It then finds `Closed` and returns. If you set the state at the end, the two call each other until the stack is full.
2. **Then the share.** After `remove()` the loop's share is gone.
3. **`remove` before `fd_.reset()`**, because a closed number may already have a new owner.
4. **`on_close_` before `fd_.reset()`**, because the owner looks the client up in a map by `fd()`.

**Wrong version 1:** `fd_.reset()` before `on_close_`. The map is asked for descriptor -1, and nobody is ever erased:

```text
  FAIL  TODO 6: when the client hangs up, on_close runs once and the object is freed
        fd() must still be valid inside on_close
```

**Wrong version 2:** no `self`. The normal run says `11/11 passed`. With `SAN=1`:

```text
==27128==ERROR: AddressSanitizer: heap-use-after-free ...
```

When the loop calls `close()`, its local share protects us. When somebody calls it from *outside* the loop, nothing does. This is why the second test run is not optional.

## TODO 7: send

```cpp
    if (state_ != State::Open) return;
    if (output_.empty() && !data.empty()) {   // nothing is queued, so we may not overtake anything
      const IoResult result = write_nonblocking(fd_.get(), data);
      if (result.status == IoStatus::Closed) return fail();
      data = data.subspan(result.count);
    }
    if (data.size() > max_buffered_ - output_.size()) return fail();
    output_.insert(output_.end(), data.begin(), data.end());
    update_interest();
```

The usual path is short: the buffer is empty, the kernel takes everything, `data` becomes empty, nothing is inserted, and `update_interest()` finds nothing to change.

The limit is written as a subtraction. `output_` never grows beyond `max_buffered_`, so the subtraction cannot go below zero. The addition `output_.size() + data.size()` could overflow with absurd values. It is the same habit as in `ByteReader`.

**Wrong version 1:** trying the kernel without asking whether `output_` is empty. Everything arrives, but not in order:

```text
  FAIL  TODO 8: new data queues behind old data, and an empty queue leaves the loop at rest
        all bytes arrived, but in the wrong order: did send() overtake the queue?
```

The check is named after TODO 8, because it needs both functions.

**Wrong version 2:** `return close();` in place of `return fail();`. The test broadcasts to a map from which `on_close` erases. Then it is a matter of luck whether you see `send() called on_close itself: use fail() and let the loop close` or a segmentation fault. The loop is walking over a map entry that no longer exists.

## TODO 8: write_output

```cpp
    if (!output_.empty()) {
      const IoResult result = write_nonblocking(fd_.get(), output_);
      if (result.status == IoStatus::Closed) return close();
      output_.erase(output_.begin(), output_.begin() + static_cast<std::ptrdiff_t>(result.count));
    }
    if (output_.empty() && state_ == State::Flushing) return close();
    update_interest();
```

Here `close()` is right, and in `send()` it was wrong. The difference is the caller. `write_output()` is called by the loop only. Nobody is walking over a map of clients at that moment.

**Wrong versions and what the tests say:**

| Mistake | Message |
|---|---|
| nothing erased | `the client got more than was sent` |
| `output_.clear()` after every write | `got.size() was 5395968, expected 8000000` |
| no close when flushing is done | `the client waited 2 seconds and got nothing` |
| `update_interest()` forgotten | `the loop never came to rest after 5000 turns` |

The number in the second message will differ on your Pi. It is module 01's short write, in new clothes.

## TODO 9: the button

```cpp
    while (const auto event = bench_.button->read_event()) {
      if (event->pressed) set_lamp(!bench_.yellow->get(), "button");
    }
```

**Wrong version 1:** no `if`. Letting go switches the lamp back, so it is on only while you hold the button.

**Wrong version 2:** `if (bench_.button->pressed()) set_lamp(…)`, without reading the event. The descriptor stays ready, and the lamp flickers as fast as the loop can turn.

**Wrong version 3:** a `bool lamp_` of your own that is flipped on each press. It is right until a client says `on`. The LED itself is the one place that knows the truth. `the lamp was on, so a press must switch it off, whoever switched it on`.

## Look at the whole

Now read `switchboard.hpp` from top to bottom. The button and the front door are two lines, one below the other:

```cpp
    loop_.add(listener_.get(), EPOLLIN, [this](std::uint32_t) { accept_client(); });
    loop_.add(bench_.button->fd(), EPOLLIN, [this](std::uint32_t) { on_button(); });
```

A piece of metal under your finger and a laptop at the other end of the house arrive through the same door. There is no thread between them, no queue and no lock, although both change the same lamp.

Two places in this file repay a second look:

- **`on_data`** asks `connection.open()` before each `lines.next()`. After `quit` the connection may already be closed, and `clients_` has erased the entry with the `LineDecoder` in it. The connection itself is still alive, because the loop holds a share. The decoder is not.
- **The destructor** removes its two handlers first, because they captured `this`. Then it moves the clients into a map of its own before it closes them, because `on_close` erases from `clients_`.

If you can explain both without looking at the comments, you have understood this module.

## Where these headers go from here

They will not change again.

| Module | Uses them for |
|---|---|
| 14 | timers and signals: two more descriptors in the same loop, and a clean way to stop |
| 15 | an HTTP server with many browsers at once |
| 17 | an MQTT client beside other work, through `fd()` and `EventLoop` |
| 22 | Sentinel: button, broker, status page and timers in one thread |

One thing the loop cannot do yet. A client that is connected and says *nothing*, not even goodbye, stays for ever: a laptop whose battery died, for example. No event ever comes. To notice that nothing happens, you need a clock in the loop. That is module 14.
