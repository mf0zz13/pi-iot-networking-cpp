# Lab walkthrough: the updater

If `./check.sh 21` passes with and without `SAN=1`, your version is right, whatever it looks like. Compare the decisions. The reference is in `m21-shipping/lab/solution`.

## TODO 1: log

```cpp
inline void log(LogLevel level, std::string_view message) {
  if (level > detail::max_log_level.load()) return;
  std::string line;
  // systemd sets JOURNAL_STREAM when stderr goes to the journal. In a terminal the prefix would
  // only be noise.
  if (std::getenv("JOURNAL_STREAM") != nullptr)
    line = "<" + std::to_string(static_cast<int>(level)) + ">";
  // One message is one line. If text from the network could contain a newline, a stranger could
  // write lines into our log that look like our own.
  for (const char c : message) line += (c == '\n' || c == '\r') ? ' ' : c;
  line += '\n';
  // A single write() for the whole line keeps lines from different threads apart. There is nowhere
  // left to report a failure to, so we ignore it.
  [[maybe_unused]] const ssize_t written = ::write(STDERR_FILENO, line.data(), line.size());
}
```

The line is built completely and then written once. Three writes for marker, text and newline would work with one thread. With two, their pieces mix.

`[[maybe_unused]]` is a promise to the compiler: yes, we know that we don't look at this. In module 01 you learned to check every `write`. Here the check would have no use, because the only place for a complaint is the log that has just failed.

## TODO 2: sd_notify

```cpp
inline bool sd_notify(std::string_view state) {
  const char* variable = std::getenv("NOTIFY_SOCKET");
  if (variable == nullptr) return false;
  const std::string_view path = variable;

  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  if (path.size() < 2 || path.size() >= sizeof address.sun_path) return false;
  if (path[0] != '/' && path[0] != '@') return false;
  std::memcpy(address.sun_path, path.data(), path.size());
  std::size_t length = offsetof(sockaddr_un, sun_path) + path.size();
  if (path[0] == '@') {
    // An "abstract" socket: a name in the kernel, not a file. The real name starts with a zero
    // byte, written as @ in the variable. Its exact length matters: every byte we pass counts as
    // part of the name, so no terminating zero here.
    address.sun_path[0] = '\0';
  } else {
    length += 1;  // a file path does include its terminating zero
  }

  const UniqueFd fd(::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) return false;
  const ssize_t sent = ::sendto(fd.get(), state.data(), state.size(), MSG_NOSIGNAL,
                                reinterpret_cast<const sockaddr*>(&address),
                                static_cast<socklen_t>(length));
  return sent == static_cast<ssize_t>(state.size());
}
```

The size check comes before the `memcpy`. The variable comes from outside, and `sun_path` has only 108 bytes.

**A wrong version people write:** `sizeof address` as the length. For the abstract socket it asks for a name with a long tail of zeros, and nobody has that name:

```text
  FAIL  sd_notify: an abstract socket, written with @ (is the address length exact?)
        test_log_notify.cpp:122: expected sd_notify("WATCHDOG=1")
```

On most systems systemd uses a file, so this bug can sleep for years.

Why no exception? Because the device must run without systemd too, at your desk. A missing listener is a fact and not an error.

## TODO 3: watchdog_interval

```cpp
  const auto microseconds = read_number("WATCHDOG_USEC");
  if (!microseconds || *microseconds == 0) return std::nullopt;
  // Child processes inherit the variables. WATCHDOG_PID says which process is really meant.
  if (std::getenv("WATCHDOG_PID") != nullptr &&
      read_number("WATCHDOG_PID") != static_cast<std::uint64_t>(::getpid()))
    return std::nullopt;
  // At least 1 ms: an interval of 0 would switch a timer off instead of making it fast.
  return std::chrono::milliseconds(std::max<std::uint64_t>(1, *microseconds / 2000));
```

An unreadable `WATCHDOG_PID` gives `nullopt` from `read_number`. That is not equal to our number, so nobody is watching. The comparison handles both cases.

**A wrong version:** dividing by 1000. The program then reports exactly at the limit. On your desk that works most of the time. On a busy Pi the message comes a moment late, and systemd kills a healthy device.

## TODO 4: sha256_hex

```cpp
  unsigned char digest[EVP_MAX_MD_SIZE];
  unsigned int length = 0;
  if (EVP_Digest(data.data(), data.size(), digest, &length, EVP_sha256(), nullptr) != 1)
    throw std::runtime_error("SHA-256 failed");
  std::string text;
  for (unsigned int i = 0; i < length; ++i) {
    char hex[3];
    std::snprintf(hex, sizeof hex, "%02x", digest[i]);
    text += hex;
  }
  return text;
```

**A wrong version:** `%x`. A byte below 16 then gives one digit, and the text is too short. The test shows it:

```text
sha256_hex(as_bytes("abc")) was ba7816bf8f1cfea4…, expected ba7816bf8f01cfea4…
```

Of the 32 bytes, on average two are below 16. So the bug hits nearly every hash, but not all.

## TODO 5: verify_ed25519

```cpp
  const std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(),
                                                                        &EVP_MD_CTX_free);
  // The digest argument is null because Ed25519 does its own hashing. For the same reason there is
  // no "update" call: it needs the whole message at once.
  if (!context || EVP_DigestVerifyInit(context.get(), nullptr, nullptr, nullptr, key.get()) != 1)
    throw std::runtime_error("cannot start the signature check");
  // Compare with 1: errors are 0 OR negative, and a negative number would count as true.
  return EVP_DigestVerify(context.get(), signature.data(), signature.size(), data.data(),
                          data.size()) == 1;
```

The last line is the lock of the whole device, and `== 1` is its bolt. Without it, the `int` turns into a `bool`, and every number except 0 is true. No test catches this one: a wrong signature gives 0, and we know no way to provoke a negative result from outside. In a review, look at such lines first.

## TODO 6: point_link

```cpp
inline void point_link(const std::filesystem::path& base, const std::string& name,
                       const std::string& version) {
  const auto temporary = base / ("." + name + ".tmp");
  std::filesystem::remove(temporary);  // may exist from a crash halfway through
  // A relative target, so that the whole BASE directory can be moved.
  std::filesystem::create_symlink("releases/" + version, temporary);
  std::filesystem::rename(temporary, base / name);
  fsync_directory(base.string());
}
```

`std::filesystem::remove` returns false if there is nothing to remove, and that is no error.

**A wrong version:** delete `BASE/name` first. All results look the same afterwards. The test with the second thread sees the difference:

```text
        BASE/current was missing 3308 times while it was switched; a power cut there leaves no release
```

## TODO 7: activate_release

The start was given: check the name, open the release folder. An unknown release fails there, before anything has changed. Then:

```cpp
  const std::string old = current_release(base_dir);
  if (old == version) return;  // or `previous` would point at the current release: no way back

  // The files just unpacked may still be only in memory. Get them onto the SD card first, or a
  // power cut could leave us with a link to a release full of empty files.
  if (::syncfs(directory.get()) < 0) throw_errno("sync release " + release);
  // `previous` first. If the power fails between the two lines, `current` is still the old release.
  // The other way round, a rollback could go back two versions instead of one.
  if (!old.empty()) detail::point_link(base, "previous", old);
  detail::point_link(base, "current", version);
```

**A wrong version:** `current` before `previous`. How can a test find an order without pulling a plug? It puts a folder in the way of `.previous.tmp`, so that step fails. In the right order nothing has happened yet:

```text
        dir.link("current") was releases/1.1.0, expected releases/1.0.0
```

Making a step fail on purpose is a good way to test what would happen if the power failed there. You will do much more of that in module 23.

No test can see the missing `syncfs`. It matters only when the power goes. Some lines you write because you have understood why.

## TODO 8: rollback_release

```cpp
inline bool rollback_release(const std::string& base_dir) {
  const std::filesystem::path base = base_dir;
  const std::string previous = detail::read_link(base / "previous");
  if (previous.empty() || previous == current_release(base_dir)) return false;
  detail::check_version(previous);
  if (!std::filesystem::is_directory(base / "releases" / previous)) return false;
  detail::point_link(base, "current", previous);
  return true;
}
```

**A wrong version:** swap the two links. It looks elegant, and the second call jumps forward into the release that has just failed. With an automatic rollback the device would swing back and forth for ever.

## TODO 9: install_update

```cpp
inline std::string install_update(const std::string& base_dir, const std::string& public_key_pem,
                                  const std::string& manifest_url, const Download& download) {
  const nk::Bytes manifest_bytes = download(manifest_url);
  const nk::Bytes signature = download(manifest_url + ".sig");
  // First of all: did we write this? Until that is settled, these bytes belong to a stranger and
  // not even our JSON parser should touch them.
  if (!nk::verify_ed25519(public_key_pem, manifest_bytes, signature))
    throw UpdateRefused("the signature of the manifest is wrong");
  const auto manifest = nk::UpdateManifest::parse(nk::to_text(manifest_bytes));

  // A signature has no date. An old manifest with an old hole in it is still correctly signed.
  // parse_version comes first and always, also on an empty device: a release named "beta" could be
  // installed there, but never compared with anything, and that would be its last update.
  const Version offered = parse_version(manifest.version);
  const std::string highest = highest_release(base_dir);
  if (!highest.empty() && offered <= parse_version(highest))
    throw UpdateRefused("version " + manifest.version + " is not newer than " + highest);

  // The signature covers the manifest, the manifest contains the hash, the hash covers the program.
  const nk::Bytes program = download(manifest.url);
  if (nk::sha256_hex(program) != manifest.sha256)
    throw UpdateRefused("the program does not match the hash in the manifest");

  store_release(base_dir, manifest.version, program);
  nk::activate_release(base_dir, manifest.version);
  remember_highest(base_dir);
  return manifest.version;
}
```

Four wrong versions, and what each one lets in:

| Wrong version | What gets in | The test says |
|---|---|---|
| parse first, then check | a stranger's text reaches the parser | `unexpected exception: JSON: expected '{' at position 0` |
| compare the versions as text | nothing gets in any more after 1.9.0 | `version 1.10.0 is not newer than 1.9.0` |
| call `parse_version` only if there is a highest version | `beta` as the first release, and after it no update at all | `expected shop.install(…) to throw ParseError` |
| compare with `current_release()` | the broken release, again after every rollback | `expected shop.install(dir, broken) to throw UpdateRefused` |

What if the power fails after `activate_release` and before `remember_highest`? Then the file is one version behind. That is why the given `highest_release()` takes the larger of the file and the current release. And `undo_update()` calls `remember_highest()` before it goes back, so the number can't get lost on that road either.

Why not write the number **before** activating? Then a power cut between the two would leave the old release running and the new one already refused. The device would wait for a version that you have no reason to make.

## What the bench showed

Here is the disaster from the lab, from a recorded run. Only the interesting lines are left:

```text
17:48:06  sentinel.service: Failed with result 'exit-code'.
17:48:06  sentinel-rollback.service: Skipped due to 'exec-condition'.
17:48:08  sentinel.service: Scheduled restart job, restart counter is at 1.
17:48:08  sentinel-rollback.service: Skipped due to 'exec-condition'.
17:48:10  sentinel.service: Scheduled restart job, restart counter is at 2.
17:48:10  sentinel-rollback.service: Skipped due to 'exec-condition'.
17:48:12  sentinel.service: Start request repeated too quickly.
17:48:12  rolled back to 1.1.0
17:48:12  version 1.1.0, start number 3
```

Three tries, six seconds, and no human. A release that never sends `READY=1` takes longer, because each try waits for `TimeoutStartSec=30`: 97 seconds in the same experiment. That still fits into the 120 seconds of the start limit, thanks to `TimeoutStartFailureMode=kill`. We tried it without that line, with a release that has a `SignalFd` and hangs. It was started every 42 seconds, and after 200 seconds there was still no rollback. These numbers belong together. If you raise the timeout to 60 seconds, three tries no longer fit, and the rollback never comes.

Both units have one line that is easy to overlook, `reset-failed`. Every start counts towards the limit of three, including the restart after a good update a minute ago. The line sets the count to zero, so the new release gets all its tries.

Look at who may do what. The service runs as `sentinel` and can't write to `/opt/sentinel`. The updater runs as `sentinel-update` and can't open a pin or restart a service. Only the lines marked `+` run as root, and they are fixed text. The public key belongs to root, so neither of the two can replace it.

One limit remains. `http_get` from module 15 accepts at most 1 MiB. The programs of this course are far below that when they are built with `-O2 -s`, and a debug build may not be. If an update fails with a message about size, look there first.

## Where this goes next

- `nk/log.hpp` and `nk/sd_notify.hpp` go into the main loop of the capstone in module 22.
- `nk/ota.hpp`, `updater.hpp` and the three units update the running device in module 23.
- The rule "highest version ever run" is your answer when somebody asks about old, correctly signed updates in the security review.

`netkit` is complete. Every header in it was written by you, and the next module puts them together.
