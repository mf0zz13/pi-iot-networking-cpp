# Lab walkthrough: the device

You have built it, or you got stuck somewhere on the way. Both are good reasons to read on. We go through milestones 2 to 8: the code, the reasons, and the wrong versions that people write most often. We built each wrong version and ran the tests on it, so the messages below are real.

The complete solution is in `m22-capstone-build/lab/solution/`.

## Milestone 2: the outbox (TODO 2a, 2b, 2c)

Four short functions share one member, `in_flight_`:

```cpp
  std::optional<std::string> next() const {
    if (in_flight_) return std::nullopt;
    if (card_.size() > 0) return card_.front();
    if (!memory_.empty()) return memory_.front();
    return std::nullopt;
  }

  void sent(std::uint16_t id) { in_flight_ = id; }

  bool acknowledged(std::uint16_t id) {
    if (in_flight_ != id) return false;
    in_flight_.reset();
    if (card_.size() > 0) {
      card_.pop_front();
      card_changed_ = true;
    } else {
      memory_.pop_front();
    }
    return true;
  }

  void connection_lost() { in_flight_.reset(); }
```

The outbox has two storage places, but only one order: everything on the card is older than everything in memory. That is why "the oldest" needs only one `if`, and why `acknowledged` finds the same reading that `next` had returned.

It even stays true when `save()` runs between `sent` and `acknowledged`. The reading was at the front of the memory, and now it is at the front of the card. It is still the oldest.

**The wrong version:** `acknowledged` without a look at the id. "Whatever is confirmed, it must be my reading." But the message `online` is confirmed as well, and so may be an old packet. Each time, a reading that nobody has received would be deleted:

```text
outbox: a lost connection means: send the same reading again
  test_m2_outbox.cpp:36: outbox.acknowledged(1) was true, expected false
```

Now the more difficult one:

```cpp
  std::size_t save(bool online) {
    std::size_t moved = 0;
    if (!online || card_.size() > 0) {
      for (; !memory_.empty(); ++moved) {
        const std::size_t dropped_before = card_.dropped();
        card_.append(memory_.front());
        memory_.pop_front();
        card_changed_ = true;
        // The card was full and gave up its oldest reading: the one that is on its way. What is at
        // the front now has not been sent, so the coming acknowledgement must not remove it.
        if (card_.dropped() != dropped_before) in_flight_.reset();
      }
    }
    if (card_changed_) card_.sync();
    card_changed_ = false;
    return moved;
  }
```

- **`!online || card_.size() > 0`.** While the broker answers and the card is empty, a reading lives in memory for a fraction of a second. Writing it to the card would only wear out the card (requirement R12). But as soon as something waits on the card, new readings must queue behind it, or the order is lost.
- **First `append`, then `pop_front`.** If the card is full of other files, `append` throws. At that moment the reading must still be somewhere.
- **The comparison of `dropped()`.** Without it, this happens: "a" is on its way, the full card drops "a", and "b" moves to the front. Then the confirmation for "a" arrives and removes "b". One reading lost by age, one by mistake. The test calls it `outbox: a full card gives up the oldest reading, also when that one is on its way`.

This is the kind of mistake for which the outbox was cut out of the device. In the running program you would need a full card, an outage and a confirmation in one particular second. In a test it is ten lines.

`measure()` connects the sensor with it:

```cpp
  void measure() {
    if (!running_) return;
    try {
      last_ = bench_.temperature->read();
      stamper_.add(*last_);
      if (!sensor_ok_) nk::log(nk::LogLevel::Info, "sensor: answers again");
      sensor_ok_ = true;
    } catch (const std::exception& problem) {   // a loose wire is not a reason to stop
      last_.reset();
      if (sensor_ok_) nk::log(nk::LogLevel::Error, std::string("sensor: ") + problem.what());
      sensor_ok_ = false;                       // one line per change, not one per measurement
    }
    for (const nk::Reading& reading : stamper_.take(bench_.simulated || clock_is_set())) {
      outbox_->add(telemetry_json(reading));
    }
    send_next();
  }
```

`sensor_ok_` remembers whether we have complained already. A loose wire would otherwise produce 8640 equal lines per day.

## Milestone 3: the uplink (TODO 3a, 3b, 3c)

```cpp
  void connect() {
    hang_up();
    const auto deadline = Clock::now() + kAttemptLimit;
    const auto left = [deadline] {
      return std::max(kAtLeast, std::chrono::ceil<std::chrono::milliseconds>(deadline - Clock::now()));
    };
    nk::UniqueFd fd = nk::tcp_connect_timeout(settings_.broker, settings_.port, left());
    nk::set_io_timeout(fd.get(), left());                    // for the TLS handshake
    auto client = std::make_unique<nk::MqttClient>(secure(std::move(fd)), options());
    client->on_ack([this](std::uint16_t id) { handlers_.acknowledged(id); });
    client->on_message([this](const nk::MqttMessage& message) { handlers_.command(message); });
    client->connect(left());
    // First listen, then say so: "online" means that commands arrive.
    client->subscribe(topics_.command, 1);
    client->publish({topics_.status, bytes("online"), 1, true});

    client_ = std::move(client);
    loop_.add(client_->fd(), EPOLLIN, [this](std::uint32_t) {
      guarded([this] { client_->process_readable(); });
    });
    tick_.arm(std::chrono::seconds(1), std::chrono::seconds(1));
  }
```

The new client is a local variable until everything has worked. If the TLS handshake fails, `client` disappears, and with it the socket. `client_` is either a finished connection or null, and never something in between.

Two answers are awaited, CONNACK and SUBACK, because the next step depends on them. The PUBACK of `online` is not. Nothing depends on it, and waiting would only lengthen the silence of the loop. It arrives like any other packet, `on_ack` reports its id, and the outbox says "not mine".

**The wrong version:** publish `online` first and subscribe afterwards. By hand you will not notice. The hand-played broker in the test does:

```text
the broker expected a packet of type 8, but type 3 came
```

Type 3 is PUBLISH, 8 is SUBSCRIBE. In the gap, somebody would see `online`, send a command, and it would go nowhere.

Then the piece from lesson 4:

```cpp
  template <class Action>
  void guarded(Action action) {
    if (!client_ || broken_) return;
    try {
      action();
    } catch (const std::exception& problem) {
      fail(problem.what());
    }
  }

  void fail(const std::string& reason) {
    if (broken_) return;   // the first reason is the interesting one
    broken_ = true;
    reason_ = reason;
    loop_.remove(client_->fd());
    report_loss_.arm(std::chrono::milliseconds(0));
  }
```

**The wrong version** destroys at once: `hang_up(); handlers_.lost(reason);`. Shorter, and it passes. We ran the outage group with it: 5/5. Built with the memory checker, as `SAN=1` does, the same code failed in the test `the connection breaks while the device is busy with an acknowledgement`. The device had read a PUBACK, sent the next reading from inside the client, failed, and destroyed that client. Everything after that ran in freed memory. If you skipped `SAN=1` during the lab, this is the reason to do it now.

The last piece is in the device:

```cpp
  void wait_for_retry() {
    uplink_->hang_up();
    outbox_->connection_lost();
    // Being connected is not enough. Two devices with the same id throw each other out all the
    // time, and each of them "connects successfully" every time.
    if (online_since_ && Clock::now() - *online_since_ >= kStable) backoff_.reset();
    online_since_.reset();
    const auto delay = backoff_.next();
    nk::log(nk::LogLevel::Info, "next try in " + std::to_string(delay.count()) + " ms");
    retry_.arm(delay);
  }
```

Module 14 asked: what is a success? There it was an answer from the other side. Here we are stricter, because MQTT has a special trap: the second client with the same id throws out the first. Two devices with the same `device_id` would each connect, reset their backoff, be thrown out, and return after half a second, for ever. With `kStable` they become slower and slower, and the log shows the pattern. No test covers this; it would have to run for more than 30 seconds.

## Milestone 4: readings travel (TODO 4a, 4b)

```cpp
  void send_next() {
    if (state_ != nk::DeviceState::Online) return;
    const auto reading = outbox_->next();
    if (!reading) return;
    if (const auto id = uplink_->publish_reading(*reading)) outbox_->sent(*id);
  }

  void acknowledged(std::uint16_t id) {
    if (!outbox_->acknowledged(id)) return;
    ++delivered_;
    send_next();
  }
```

It looks like too little code for the most important promise of the device. The promise is kept elsewhere: the reading stays in the outbox, and these functions only push. One confirmation pulls the next reading, like a chain.

`send_next()` is called from four places: after a measurement, after a confirmation, after coming online and after saving. It is harmless to call it too often, since it looks at the state and at the outbox itself. A function that decides for itself whether there is something to do is easier to use than one with rules for its callers.

**The wrong version** removes the reading right after sending. "It is QoS 1, so it will arrive." But `MqttClient` never sends anything twice.

```text
a second reading was sent before the first one was acknowledged
```

The interesting part: the big test with the real outage stayed green with this version. It loses a reading only if the connection breaks between PUBLISH and PUBACK, and that is a matter of luck. That is why the group also has a broker that is played by hand. A test for a rare moment must create the moment.

## Milestone 5: commands (TODO 5a)

```cpp
  void obey(const nk::MqttMessage& message) {
    try {
      if (message.retain) throw nk::ParseError("a retained command is old news");
      const std::string text = nk::to_text(message.payload);
      const auto fields = nk::parse_flat_json(text);
      const auto cmd = fields.find("cmd");
      if (cmd != fields.end() && cmd->second == "report") {
        measure();
        nk::log(nk::LogLevel::Info, "command: report");
      } else {
        nk::log(nk::LogLevel::Info, "command: " + apply_command(bench_, text));
      }
    } catch (const nk::ParseError& problem) {
      nk::log(nk::LogLevel::Warning, std::string("command refused: ") + problem.what());
    }
  }
```

Three kinds of trouble, one `catch`: a retained message, text that is not JSON, and a command that `apply_command` does not know. A new command gets a new branch here and no new topic, as module 17 has fixed it.

**The wrong version** forgets the `catch`. Then a stranger's `red on` flies out of the handler, through `process_readable()`, into `guarded`. The device ends the connection because of it, and the log says:

```text
JSON: expected '{' at position 0
```

One word on a topic, and the device is offline. After the reconnect, the next word. That would be a very cheap way to switch off somebody's device.

And why did red go off at the end of the bench experiment? The state changed twice. At every change, `show()` sets all three LEDs. That is the rule from lesson 2.

## Milestone 6: the page (TODO 6a, 6b)

```cpp
inline std::string to_json(const Snapshot& s) {
  nk::JsonObject json;
  json.add("device", s.device)
      .add("version", s.version)
      .add("state", s.state)
      .add("uptime_s", s.uptime_s)
      .add("waiting", s.waiting)
      .add("delivered", s.delivered)
      .add("dropped", s.dropped)
      .add("red", s.red)
      .add("yellow", s.yellow)
      .add("green", s.green);
  // "No value" is honest. A 0 would look like a cold day.
  if (s.last) json.add(s.last->metric, std::round(s.last->value * 1000) / 1000);
  return json.str() + "\n";
}

  nk::HttpResponse answer(const nk::HttpRequest& request) const {
    const bool page = request.target == "/";
    if (!page && request.target != "/api/status") {
      return {404, {{"Content-Type", "text/plain"}}, "There is nothing here.\n"};
    }
    if (request.method != "GET") {
      return {405, {{"Content-Type", "text/plain"}, {"Allow", "GET"}}, "This page is read-only.\n"};
    }
    // Ask now, not earlier: the visitor wants to know how the device is at this moment.
    if (page) return {200, {{"Content-Type", "text/html; charset=utf-8"}}, to_html(look_())};
    return {200, {{"Content-Type", "application/json"}}, to_json(look_())};
  }
```

First "does it exist?", then "may you do that?". Whoever asks in the other order answers `PUT /nowhere` with 405, "this page is read-only", about a page that does not exist. The test finds it: `status was 405, expected 404`.

`look_()` is called inside the answer. A snapshot from the last measurement would be easier, and it would show the state `Online` for ten seconds after the connection had gone.

## Milestone 7: discovery (TODO 7a, 7b)

```cpp
  void answer() {
    try {
      const auto question = nk::udp_receive(socket_.get(), std::chrono::milliseconds(0));
      if (!question) return;
      if (const auto reply = answer_to(question->data, settings_.device_id, service_port_)) {
        nk::udp_send(socket_.get(), question->from, *reply);
      }
    } catch (const std::system_error&) {
      // The network went away between the question and the answer. The finder will ask again.
    }
  }

  void announce() {
    join();
    announcement_ = encode_discovery({DiscoveryKind::Announcement, std::random_device{}(),
                                      service_port_, settings_.device_id});
    copies_left_ = 3;
    copies_.arm(std::chrono::milliseconds(0), std::chrono::milliseconds(60));
  }

  void send_copy() {
    try {
      nk::udp_send(socket_.get(), nk::resolve(discovery_group, announcement_port, SOCK_DGRAM).front(),
                   announcement_);
    } catch (const std::system_error& problem) {
      nk::log(nk::LogLevel::Warning, std::string("announcement: ") + problem.what());
      copies_left_ = 1;   // no network now means no network in 60 ms
    }
    if (--copies_left_ == 0) copies_.disarm();
  }
```

`udp_receive` with a time of 0 only looks. If you forget to read, you get the spinning loop from lesson 4.

The call of `join()` in `announce()` is a second chance. The given code in `Beacon` joins the group right at the start and tries again every 10 seconds until it works. Our first version joined whenever the device came online, and that was wrong. With the broker on the same Pi, the device is online long before the Wi-Fi is, so joining failed once and nobody tried again. And without a broker it never joined at all, although an offline device is the very one that you look for.

In module 10, `announce` slept 60 ms between the copies. Here that would be 120 ms in which nobody else is served. The number is small, but the habit is dangerous, so the waiting moves into a timer and the state into two members.

**The wrong version** makes a new id in `send_copy()`. A listener recognises copies by their id, so one press would look like three:

```text
the three copies must have the same id, or a listener counts three events
```

## Milestone 8: locked and on duty (TODO 8a, 8b)

```cpp
  std::unique_ptr<nk::Stream> secure(nk::UniqueFd fd) const {
    if (!tls_) return std::make_unique<nk::TcpStream>(std::move(fd));
    return nk::TlsStream::connect(*tls_, std::move(fd), settings_.broker);
  }

  void report_ready() {
    nk::sd_notify("READY=1");
    if (const auto interval = nk::watchdog_interval()) watchdog_.arm(*interval, *interval);
  }

  void say_goodbye() {
    nk::sd_notify("STOPPING=1");
    if (running_) {
      save();                  // first what cannot be repeated, then the courtesies
      uplink_->say_goodbye();
    }
    loop_.stop();
  }
```

`secure` is two lines, because module 16 did the work. The name comes from the settings, never from the network. Whoever could choose the name could choose the certificate.

**The wrong version** calls `report_ready()` when the device comes online. It sounds logical, and with a running broker nobody notices. Without one:

```text
systemd is still waiting for "READY=1"
```

After 30 seconds, systemd would kill a device that measures and saves. After three rounds, the rollback would blame the release for your router. The other wrong version leaves out `save()` in the goodbye. Everything looks fine, the exit code is 0, and up to a minute of readings is gone:

```text
the readings of the first run are gone
```

## What Sentinel can rely on, and what is still open

| Promise | Kept by |
|---|---|
| nothing is lost in an outage | `Outbox`, and one reading at a time |
| the longest silence of the loop is known | a limit for every step in `connect()`, and the sum in lesson 2 |
| nobody destroys a part from inside | `fail()` and `report_loss_` |
| the outside can judge it | `/api/status`, the status topic, the journal |

Three things are open. All tests ran with friendly partners: a broker that is there or not there. Nobody has cut a packet in half or delayed one by ten seconds. The device has never run for a whole day. And its broker is still in your home.

Module 23 is about exactly these three.
