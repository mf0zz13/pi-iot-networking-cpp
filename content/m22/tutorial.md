# Tutorial: first light

We build milestone 1 together. At the end, `sentinel` reads its settings, shows its state on three LEDs, survives a mistake in the file and ends politely. It does nothing useful yet, and from now on it always runs.

You need the circuit, your Pi and about 50 minutes. Before you begin, stop the service from module 21. It owns the GPIO lines, and only one program can have them:

```text
pi@sentinel:~ $ sudo systemctl disable --now sentinel
```

You work directly in the starter of the lab, `m22-capstone-build/lab/starter/`. What you write here is the ground on which the lab stands. (Without the breadboard, put `NK_SIM=1` in front of the program. The LEDs then appear as text, as in the outputs below, which were recorded that way.)

## Step 1: Meet the skeleton

**Goal:** run the program before you have written a line of it.

First a settings file for the bench. `nano ~/bench.conf`:

```conf
device_id    = sentinel-01
broker       = localhost
port         = 1883
tls          = false
interval_s   = 5
save_every_s = 10
spool_file   = /tmp/sentinel.spool
http_port    = 8080
```

```text
pi@sentinel:~ $ cd ~/course/code
$ cmake -S m22-capstone-build -B build/m22
$ cmake --build build/m22 -j2 --target lab_sentinel test_m1_boot
$ ./build/m22/lab_sentinel ~/bench.conf
```

**What you should see:** all three LEDs light up and stay on. Press Ctrl-C after a few seconds.

```text
[red] ON
[yellow] ON
[green] ON
TODO 1c: boot
^C
TODO 1b: handle events
goodbye
```

**Why.** The program has a loop, a bench, a signal descriptor and a state, `Booting`. The lamp test comes from the constructor of `Device`: all LEDs on, and a timer that calls `boot()` after one second. `boot()` is a stand-in and says so.

Open `lab/starter/` and look around for five minutes. Read `sentinel.cpp` completely; it is short and finished. In `device.hpp` read the constructor and the list of members at the end. Don't try to understand every line. Find the arrows of the drawing in lesson 2.

## Step 2: Settings (TODO 1a)

**Goal:** a mistake in the file is found at the start, with a sentence that helps.

In `settings.hpp`, `struct Settings` lists every value, and two small functions are given: `in_range` and `port_number`. Replace the body of `read_settings`:

```cpp
inline Settings read_settings(const nk::Config& config) {
  Settings s;
  s.device_id = config.require("device_id");
  if (!valid_device_id(s.device_id)) {
    throw nk::ParseError("config: 'device_id': use 1 to 32 of a-z, 0-9 and -");
  }

  s.broker = config.require("broker");
  s.port = port_number(config, "port", 8883, 1);
  s.tls = config.get_bool("tls", true);
  // Without TLS, everybody on the way can read the password and send commands of their own. On the
  // inside of one machine there is nobody on the way.
  if (!s.tls && s.broker != "localhost" && s.broker != "127.0.0.1") {
    throw nk::ParseError("config: 'tls = false' is only for a broker on this Pi");
  }
  s.ca_file = config.get_or("ca_file", "");
  s.user = config.get_or("user", s.device_id);
  // Not from the file: people copy settings files, and send them to somebody who is helping.
  if (const char* password = std::getenv("MQTT_PASSWORD")) s.password = password;
  s.keep_alive = std::chrono::seconds(in_range(config, "keep_alive_s", 30, 2, 3600));

  s.interval = std::chrono::seconds(in_range(config, "interval_s", 10, 1, 3600));
  s.spool_file = config.require("spool_file");
  s.spool_max = static_cast<std::size_t>(in_range(config, "spool_max", 8640, 1, 100'000));
  s.save_every = std::chrono::seconds(in_range(config, "save_every_s", 60, 1, 3600));

  s.http_address = config.get_or("http_address", "127.0.0.1");   // open it on purpose, or not at all
  s.http_port = port_number(config, "http_port", 8080, 0);
  s.discovery_port = port_number(config, "discovery_port", 7011, 0);
  s.lan_address = config.get_or("lan_address", "0.0.0.0");
  return s;
}
```

**Run it:**

```text
$ cmake --build build/m22 -j2 --target lab_sentinel test_m1_boot
$ ./build/m22/test_m1_boot | tail -1
3/5 passed
```

**Why.** Look at the defaults. Each one is the *safe* choice, and the convenient one has to be written down: TLS is on, and the page is visible only on the Pi itself. A person who forgets a line gets a closed door, not an open one.

The rule about `tls = false` is requirement R5 as code. The device refuses to run in a way that would send a password in the clear across a network. A comment in a manual could not do that.

> **Common mistake:** Reading a setting at the place where it is needed, perhaps hours after the start. Then a typing error in `keep_alive_s` shows up with the first connection. Here everything is read and checked in one place, in the first second.

## Step 3: One function for all changes (TODO 1b)

**Goal:** the state changes in exactly one place, and every change is visible.

In `device.hpp`:

```cpp
  void handle(nk::DeviceEvent event) {
    const nk::DeviceState before = state_;
    state_ = nk::next_state(state_, event);
    if (state_ == before) return;
    nk::log(nk::LogLevel::Info, std::string(to_string(before)) + " --" + to_string(event) + "--> " +
                                    to_string(state_));
    show();
    switch (state_) {
      case nk::DeviceState::Connecting: connect(); break;
      case nk::DeviceState::Online: came_online(); break;
      case nk::DeviceState::Backoff: wait_for_retry(); break;
      case nk::DeviceState::Stopping: say_goodbye(); break;
      case nk::DeviceState::Booting:
      case nk::DeviceState::Fault: break;
    }
  }
```

**Run it:** build, start, and press Ctrl-C after two seconds.

```text
[green] ON
TODO 1c: boot
^C
Booting --StopRequested--> Stopping
[red] off
[yellow] off
[green] off
TODO 1d: save, then sign off
goodbye
```

**Why.** You know this function from `field_node`. `next_state` decides, and it is a pure function with a test of its own. `handle` only carries out what the new state asks for. The order inside is on purpose: first the log and the LEDs, then the work. `connect()` may take seconds, and during that time the yellow LED must already be on.

There is no `default:` in the `switch`. If somebody adds a state one day, the compiler complains here.

## Step 4: Boot (TODO 1c)

**Goal:** all parts come to life, or the red LED says that a person must come.

```cpp
  void boot() {
    try {
      settings_ = read_settings(nk::Config::load(settings_file_));
      outbox_.emplace(settings_.spool_file, settings_.spool_max);
      uplink_.emplace(loop_, settings_,
                      Uplink::Handlers{[this](std::uint16_t id) { acknowledged(id); },
                                       [this](const nk::MqttMessage& message) { obey(message); },
                                       [this](const std::string& reason) {
                                         nk::log(nk::LogLevel::Warning, reason);
                                         handle(nk::DeviceEvent::ConnectionLost);
                                       }});
      page_.emplace(loop_, settings_, [this] { return snapshot(); });
      beacon_.emplace(loop_, settings_, page_->port());
    } catch (const std::exception& problem) {
      nk::log(nk::LogLevel::Error, problem.what());
      return handle(nk::DeviceEvent::BootFailed);
    }
    running_ = true;
    nk::log(nk::LogLevel::Info, settings_.device_id + ", version " + program_version() + ", " +
                                    std::to_string(outbox_->size()) + " readings from last time");
    nk::log(nk::LogLevel::Info, "status page on port " + std::to_string(page_->port()) +
                                    ", discovery on port " + std::to_string(beacon_->port()));
    measure_.arm(std::chrono::milliseconds(0), settings_.interval);
    save_.arm(settings_.save_every, settings_.save_every);

    report_ready();
    handle(nk::DeviceEvent::BootOk);
  }
```

**Run it:**

```text
sentinel-01, version dev, 0 readings from last time
status page on port 8080, discovery on port 7011
TODO 8b: talk to systemd
Booting --BootOk--> Connecting
[red] off
[green] off
TODO 3a: connect to the broker
the uplink cannot connect yet
Connecting --ConnectFailed--> Backoff
[red] ON
TODO 3c: wait and try again
TODO 2c: measure
```

Red and yellow: "waiting for the next try". There is no next try yet, because milestone 3 will build it. Now make a mistake on purpose. Change the port in `~/bench.conf` to `88e3` and start again:

```text
config: 'port' should be a whole number, not '88e3'
Booting --BootFailed--> Fault
[yellow] off
[green] off
```

Only red. The program keeps running, so that the LED stays on for whoever comes to look. Ctrl-C still works. Correct the port again.

**Why.** `std::optional` with `emplace` builds a part in place, at the moment when its settings are known. The three small functions in `Uplink::Handlers` are the arrows of the drawing: this is the only place where uplink and outbox meet, and neither of them knows it.

Everything that can be wrong before the first connection throws an exception here: a missing setting, a CA file that is not there, a port that is taken. One `catch` turns all of them into one event.

> **Pi 4B limit:** The Pi is often faster than its network. When a service starts at boot, the Wi-Fi may need another ten seconds. A missing network must therefore never lead to Fault. That is why nothing in `boot()` talks to anybody.

## Step 5: The goodbye (TODO 1d)

**Goal:** the order in which things end.

```cpp
  void say_goodbye() {
    // TODO 8b: tell systemd first.
    if (running_) {
      save();                  // first what cannot be repeated, then the courtesies
      uplink_->say_goodbye();
    }
    loop_.stop();
  }
```

**Run it:**

```text
$ cmake --build build/m22 -j2 --target lab_sentinel test_m1_boot
$ ./build/m22/test_m1_boot
  ok    settings: safe and useful values when the file says nothing
  ok    settings: what cannot be right is refused at the start
  ok    settings: no TLS only towards this very machine
  ok    a mistake in the settings: red LED, a reason in the log, and still a clean end
  ok    good settings: lamp test, then the first attempt to connect
5/5 passed
```

**Why.** These five were green after step 4 already, and the goodbye was still a stand-in. A test shows that something works. It never shows that nothing is missing. The test for this function comes in milestone 8, when there are readings to save.

`save()` comes first because it is the only thing that cannot be made up for later. If the broker hangs during the farewell and systemd loses patience, the readings are on the card. And why the `running_`? In Fault there is no outbox. `outbox_->save(…)` on an empty `optional` would be a crash during a shutdown, one of the most annoying kinds.

## Step 6: On the breadboard, and a copy

**Goal:** see milestone 1 on real LEDs and keep it.

Start it without `NK_SIM`. No `sudo`: your user is in the groups `gpio` and `i2c`. Go through this list and look at the breadboard, not at the screen:

| You do | LEDs |
|---|---|
| start the program | all three for one second |
| wait | red and yellow |
| Ctrl-C | all off |
| start with a broken settings file | all three, then only red |

If one LED stays dark during the lamp test, you have just found out what the lamp test is for. Check the wiring as in module 03, with the power off.

Then keep the state:

```text
$ cp -r m22-capstone-build/lab/starter ~/m1-works
```

The same milestone, squeezed into one file without the later parts, is in `m22-capstone-build/tutorial/first_light.cpp`. Compare with it when something is not right. It has one trick of its own: its "connection" only knocks at the broker's door. With your mosquitto running, green goes on. With `sudo systemctl stop mosquitto`, red and yellow. A door that opens is not yet a broker that obeys the protocol, and in milestone 3 you will do it properly.

## What you built

A program with settings that cannot lie, a state that everybody can see, and an orderly end. Seven milestones are left. Each one puts content into two or three stand-ins, and the program will run the whole time.
