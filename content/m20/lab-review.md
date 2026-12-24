# Lab review: settings, a state machine and a spool

Compare each part with your own. If all tests pass and your code looks different, that is fine. Read the "wrong version" parts anyway. They are the bugs you will meet in other people's code.

## TODO 1: Config::parse

```cpp
    Config config;
    for (int number = 1; !text.empty(); ++number) {
      const auto newline = text.find('\n');
      const std::string_view line = trim(without_comment(text.substr(0, newline)));
      text = newline == std::string_view::npos ? "" : text.substr(newline + 1);
      if (line.empty()) continue;

      const std::string where = "config line " + std::to_string(number) + ": ";
      const auto equals = line.find('=');  // the first one: the value may contain more
      if (equals == std::string_view::npos) throw ParseError(where + "expected key = value");
      const std::string key(trim(line.substr(0, equals)));
      if (key.empty()) throw ParseError(where + "nothing in front of the =");
      // Which of two lines did the author mean? Asking is better than guessing.
      if (!config.values_.emplace(key, trim(line.substr(equals + 1))).second)
        throw ParseError(where + "'" + key + "' is already set above");
    }
    return config;
```

The line number is counted in the `for`, before any `continue`. So empty lines and comments count, and the number agrees with what an editor shows. `text` gets shorter before the line is examined. That way no path through the loop can forget it and run for ever.

**Wrong version 1:** `values_[key] = value`. It works, and the last of two equal keys wins without a word. The test wants `'a' is already set above`.

**Wrong version 2:** `rfind('=')`. All simple files work, until a value contains a `=`:

```text
  FAIL  TODO 1: empty lines and comments are skipped, and the first = counts
        only the first '=' separates
        got:      (not set)
        expected: http://x/?a=b
```

`(not set)`, because the key has become `url = http://x/?a`.

## TODO 2: Config::get_int

```cpp
    const auto text = get(key);
    if (!text) return def;
    long value = 0;
    const char* end = text->data() + text->size();
    const auto [stopped, error] = std::from_chars(text->data(), end, value);
    if (error != std::errc{} || stopped != end)
      throw ParseError("config: '" + key + "' should be a whole number, not '" + *text + "'");
    return value;
```

`auto [stopped, error]` takes the two members of the result apart and gives them names. You can write `result.ptr` and `result.ec` as well.

**Wrong version:** without `stopped != end`. Then `60s` is 60, `1.5` is 1, and `0x10` is 0. The last one is the worst: a zero that nobody wrote.

```text
        the value '60s' must not become a number, and not the default either
        got:      60
```

## TODO 3: next_state

```cpp
  if (event == DeviceEvent::StopRequested) return DeviceState::Stopping;
  switch (state) {
    case DeviceState::Booting:
      if (event == DeviceEvent::BootOk) return DeviceState::Connecting;
      if (event == DeviceEvent::BootFailed) return DeviceState::Fault;
      break;
    case DeviceState::Connecting:
      if (event == DeviceEvent::Connected) return DeviceState::Online;
      if (event == DeviceEvent::ConnectFailed) return DeviceState::Backoff;
      if (event == DeviceEvent::ConnectionLost) return DeviceState::Backoff;  // lost mid-handshake
      break;
    case DeviceState::Online:
      if (event == DeviceEvent::ConnectionLost) return DeviceState::Backoff;
      break;
    case DeviceState::Backoff:
      if (event == DeviceEvent::RetryTimer) return DeviceState::Connecting;
      break;
    case DeviceState::Fault:  // needs a person or a restart; retrying cannot fix a bad config
    case DeviceState::Stopping:
      break;
  }
  return state;
```

What holds for every state stands in front of the switch. "Nothing changes" is written once, at the end. The two empty cases are not superfluous: they say "I have thought about these", and without them the compiler warns.

**Wrong version:** the forgotten arrow. TCP is up, and the broker goes away before it answers. Then `ConnectionLost` arrives while `Connecting`:

```text
        Connecting + ConnectionLost gave Connecting, expected Backoff
```

In the field, that device would stand there with a yellow LED for ever. No timer is running in that state, so no event would ever come.

## TODO 4: leds_for

```cpp
  switch (state) {
    case DeviceState::Booting: return {true, true, true};  // lamp test: a dead LED shows up here
    case DeviceState::Connecting: return {false, true, false};
    case DeviceState::Online: return {false, false, true};
    case DeviceState::Backoff: return {true, true, false};
    case DeviceState::Fault: return {true, false, false};
    case DeviceState::Stopping: return {false, false, false};
  }
  return {true, false, false};
```

The line after the switch is never reached, but the compiler cannot know that: an `enum class` can hold a number without a name. If it ever happens, red is the honest colour.

## TODO 5: load

```cpp
    const Bytes data = read_file();
    ByteReader in(data);
    bool damaged = false;
    while (in.remaining() > 0) {
      if (in.remaining() < kHeaderSize) return true;  // torn inside a header
      const std::uint32_t length = in.u32();
      const std::uint32_t crc = in.u32();
      // A torn record, or a length that is garbage. Either way we cannot know where the next
      // record starts, so stop here.
      if (length == 0 || length > kMaxRecordSize || length > in.remaining()) return true;
      const ByteView bytes = in.bytes(length);
      if (crc32(bytes) != crc) {
        damaged = true;  // lose this one record, but try the ones behind it
        continue;
      }
      records_.push_back(to_text(bytes));
      ++records_in_file_;
      // Not counted as dropped: in a file this long, the oldest were finished before the restart.
      if (records_.size() > max_records_) records_.pop_front();
    }
    file_size_ = data.size();
    return damaged;
```

The early returns do not set `file_size_`. They need not: after damage, the constructor calls `compact()`, and that sets it. If you forget it at the end, though, everything looks fine until the card is full. Then the repair of a half-written record cuts the file at 0, and takes everything with it:

```text
  FAIL  TODO 6: a write that fails halfway leaves no trace (needs file_size_ from TODO 5)
        got:      third
        expected: first,third
```

**Wrong version 1:** no check for `length == 0`. A hundred zero bytes behind the last record look like twelve empty records with a correct CRC, and they stay in the file: `got: (damaged)`.

**Wrong version 2:** `return true` for a wrong CRC. One flipped bit in an old record then costs all newer ones: `got: aaa`, `expected: aaa,cccc`.

## TODO 6: append

```cpp
    if (record.empty() || record.size() > kMaxRecordSize)
      throw std::invalid_argument("Spool: a record must be 1 to 65536 bytes");
    if (records_in_file_ - records_.size() >= max_records_) compact();

    write_to_file(encode(record));
    ++records_in_file_;
    records_.emplace_back(record);
    if (records_.size() > max_records_) {
      records_.pop_front();
      ++dropped_;
    }
```

The order is the lesson: the call that can fail comes first, the bookkeeping afterwards. An exception from `write_to_file` leaves memory and file as they were.

Why does a full spool not rewrite its file for every dropped record? Rewriting costs `max_records` records each time. We wait until as many are finished as may be waiting. Then the file holds at most twice `max_records`, and on average each record is written about twice in its life. That bound is what the test with 60 bytes checks. Without the `compact` line you get `largest was 890, expected 60`.

## TODO 7: pop_front

```cpp
    if (records_.empty()) return;
    records_.pop_front();
    if (!records_.empty()) return;
    // Everything is finished, so the file can be emptied in place.
    if (::ftruncate(fd_.get(), 0) < 0) throw_errno("truncate " + path_);
    records_in_file_ = 0;
    file_size_ = 0;
```

You cannot cut something off at the *front* of a file. So a popped record is only forgotten in memory. The exception is the last one: an empty file has nothing in front. Because the file was opened with `O_APPEND`, the next record goes to the new end, at position 0.

## TODO 8: compact

```cpp
    write_all(fresh.get(), data, temporary);
    if (::fsync(fresh.get()) < 0) throw_errno("fsync " + temporary);
    if (::rename(temporary.c_str(), path_.c_str()) < 0) throw_errno("rename " + temporary);
    fd_ = std::move(fresh);  // the old descriptor still points at the old, now nameless, file
    records_in_file_ = records_.size();
    file_size_ = data.size();
    fsync_directory(directory());
```

(The lines above it, which collect `data`, were given.) A crash before the `rename` leaves the old file and a `.tmp` that the next compaction overwrites. A crash after it leaves the new file. There is no third case.

**Wrong version 1:** `fd_` stays the old descriptor. Nothing fails. All later appends are written, with a correct CRC, into a file without a name:

```text
        append() after the compaction must go to the new file
        got:      aaa
        expected: aaa,next
```

**Wrong version 2:** no `fsync` before the `rename`. Every restart works, every kill test passes. Only a power cut would show it, months later. So the test watches the calls:

```text
        got:      fsync-directory rename fsync-directory 
        expected: fsync-directory fsync-file rename fsync-directory 
```

The first `fsync-directory` belongs to the constructor: the spool file may be new, and its name must be safe, too.

## TODO 9: sync

```cpp
    // If we restarted now, the newest max_records in the file would be loaded. If that is more
    // than we still hold, popped records would come back, so rewrite the file without them.
    if (std::min(records_in_file_, max_records_) > records_.size()) {
      compact();
    } else if (::fsync(fd_.get()) < 0) {
      throw_errno("fsync " + path_);
    }
```

Take `max_records_` = 3 and four appended records, so one was *dropped*. The file holds 4, memory holds 3. `load()` would keep the newest three, which are the right ones: `min(4, 3) > 3` is false, and `fsync` is enough. Now pop one. `min(4, 3) > 2` is true, so the file has to be rewritten.

**Wrong version:** `records_in_file_ > records_.size()`. It is correct, but during a long outage it rewrites the whole file every minute, although nothing was popped. With 8,640 records, that is a megabyte per minute for six new readings. The test sees a `rename` where one `fsync` was enough.

## How field_node uses all this

Read `handle` first. It is the function from lesson 2: `next_state` decides, `show` calculates the LEDs, and a `switch` does what belongs to entering a state. Then follow one reading:

| Where | When it moves on |
|---|---|
| `undated_` | when the clock has been set. Its age on the steady clock gives `time_ms` |
| `fresh_`, in memory | online: after the PUBACK it is deleted. Offline: once per `save_every_s` it goes to the spool |
| `spool_`, on the card | after the PUBACK, `pop_front()` |

`save()` leaves the card alone while the broker answers and the spool is empty. An earlier version of this program did not. It moved the one reading that was still waiting for its PUBACK to the card, every minute, all day long, and every test passed. Only counting the writes showed it.

`in_flight_` holds the packet id of the one reading that is under way. One at a time is slow, but simple, and the order is right by itself. When the connection is lost, `in_flight_` is forgotten, the reading is still at the front, and it is sent again. That is where duplicates come from.

What is not covered? A power cut can take the readings of the last `save_every_s` seconds, and those that still wait for the clock. That is a decision with a price, not an oversight. Write such decisions down.

## Where these headers go from here

| Module | Uses them for |
|---|---|
| 21 | runs the device as a service that starts at boot, and restarts it when it freezes |
| 22 | Sentinel: `Config` for its settings, `DeviceState` for its LEDs, `Spool` between sensor and broker |
| 23 | pulls the plug on purpose, for 24 hours |

`field_node` survives almost everything now, except one thing: when it dies, somebody has to start it again. In module 21, that somebody is Linux.
