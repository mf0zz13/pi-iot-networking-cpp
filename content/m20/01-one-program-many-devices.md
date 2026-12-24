# One program, many devices: settings and identity

**Where we are.** In module 17 you built a device that talks to a broker. You told it where the broker is, who it is and which CA file to use, all on the command line. That works while you sit in front of it. This module is about the time after that, when the device hangs in a greenhouse and nobody is there to type.

Three things will happen to it out there. The power will fail in the middle of a write. The network will come and go. And after every power cut the clock will be wrong. This module builds the parts that cope with that. The first part is small: a device must know its settings and its own name.

## Why settings live in a file

Suppose you build ten devices. If the broker's name is a constant in the C++ code, you have to compile again when the broker moves. If the device's name is a constant, you need ten different programs.

> **Key term — configuration file:** a text file with everything that differs from device to device, or that may change after shipping. The program is the same everywhere.

Think of a rental car. Every car of a model is identical when it leaves the factory. The number plate and the seat position come later, and nobody opens the engine for them.

Our format is the simplest one that works:

```conf
# Sentinel in the greenhouse
device_id = sentinel-01
broker    = sentinel.local
port      = 8883          # MQTT over TLS
```

| Rule | Why |
|---|---|
| one `key = value` per line | easy to read, easy to report by line number |
| only the first `=` separates | `url = http://x/?a=b` must work |
| spaces around key and value are cut off, and so is `\r` | people align columns, and Windows editors end lines with `\r\n` |
| `#` starts a comment at the start of a line or after a space | so `pass#word` stays a value, and `8883 # TLS` is a number |
| the same key twice is an error | which of the two did the author mean? |
| a value that makes no sense is an error | see below |

The last rule is the important one. Somebody writes `interval_s = 60s`. The program expects a number. Should it use the default of 10 and carry on?

It would look helpful. But the device would now report six times as often as its owner believes, and nobody would ever find out why the data bill is so high. A default is for a setting that is **absent**. A setting that is **wrong** must stop the program at the start, with a message that names the line or the key. At the start somebody is looking.

> **Common mistake:** Putting passwords into the settings file and the settings file into git. Keep secrets apart. Our programs go on taking the password from the environment variable `MQTT_PASSWORD`, as in module 17. If a file must hold a secret, make it readable for its owner only: `chmod 600`.

## Where a name comes from

The device id is a topic level, the MQTT client id and the user name. Two devices with the same id throw each other off the broker, again and again. So it has to be unique. Where can the Pi get one?

| Source | Unique? | Survives a new SD card? | Fit for a topic? |
|---|---|---|---|
| host name (`sentinel`) | no, you choose it, and a copied card copies it | no | maybe |
| `/etc/machine-id` | no longer, once you copy the card | no | it is meant to stay private |
| MAC address (module 06) | yes | yes, it is in the hardware | two of them: Ethernet and Wi-Fi |
| serial number of the processor | yes | yes | yes, a part of it |
| `device_id` in the settings | if you take care | no | yes, and people can read it |

You will copy SD cards. Everybody who builds a second device does. Then everything that is stored *on the card* exists twice. The serial number is inside the processor, so it cannot be copied.

Our rule: the settings file may give the name. If it does not, the program takes `pi-` and the last eight digits of the serial number. On the Pi, the kernel shows the number as a file, `/proc/device-tree/serial-number`.

> **Key term — device identity:** the name by which the rest of the world knows one particular device. It says who the device *claims* to be. It proves nothing: a serial number is printed in logs and visible in topics. The proof is the password or the client certificate.

## See it in C++

`demos/who_am_i.cpp` reads a settings file, shows what it understood, and decides on a name:

```cpp
// Which device am I? The settings file may say so. If it does not, use the number inside the chip.
//   who_am_i SETTINGS_FILE [SERIAL_FILE]
#include <algorithm>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

struct Setting {
  std::string key, value;
};

// Cuts spaces off both ends. \r is there because the file may come from a Windows editor.
std::string_view trim(std::string_view text) {
  constexpr std::string_view space = " \t\r";
  const auto first = text.find_first_not_of(space);
  if (first == std::string_view::npos) return "";
  return text.substr(first, text.find_last_not_of(space) - first + 1);
}

// "device_id = sentinel-01" → {"device_id", "sentinel-01"}; nullopt if there is no '='.
std::optional<Setting> split_setting(std::string_view line) {
  const auto equals = line.find('=');   // the first one: the value may contain more of them
  if (equals == std::string_view::npos) return std::nullopt;
  return Setting{std::string(trim(line.substr(0, equals))), std::string(trim(line.substr(equals + 1)))};
}

// The rule from module 17: 1 to 32 characters, a-z, 0-9 and '-'.
bool valid_device_id(std::string_view id) {
  const auto allowed = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; };
  return !id.empty() && id.size() <= 32 && std::all_of(id.begin(), id.end(), allowed);
}

std::string id_from_serial(const std::string& path) {
  std::ifstream file(path);
  std::string serial;
  std::getline(file, serial, '\0');   // the kernel ends this text with a zero byte
  serial = trim(serial.substr(0, serial.find('\n')));
  if (serial.size() < 8) throw std::runtime_error("no serial number in " + path + ": set device_id");
  return "pi-" + serial.substr(serial.size() - 8);
}

int main(int argc, char** argv) {
  if (argc < 2 || argc > 3) {
    std::cerr << "usage: who_am_i SETTINGS_FILE [SERIAL_FILE]\n";
    return 2;
  }
  try {
    std::ifstream file(argv[1]);
    if (!file) throw std::runtime_error(std::string("cannot open ") + argv[1]);
    std::string id;
    for (std::string line; std::getline(file, line);) {
      const auto setting = split_setting(line);
      if (!setting) continue;
      std::cout << '[' << setting->key << "] = [" << setting->value << "]\n";
      if (setting->key == "device_id") id = setting->value;
    }
    const bool named = !id.empty();
    if (!named) id = id_from_serial(argc == 3 ? argv[2] : "/proc/device-tree/serial-number");
    if (!valid_device_id(id)) throw std::runtime_error("device id '" + id + "' is not usable in a topic");
    std::cout << "I am " << id << (named ? " (from the settings)\n" : " (from the chip)\n")
              << "I report to sentinel/" << id << "/telemetry\n";
  } catch (const std::exception& problem) {
    std::cerr << "who_am_i: " << problem.what() << "\n";
    return 1;
  }
}
```

- `trim` works on a `std::string_view`, so nothing is copied while we look. `find_first_not_of` gives the position of the first character that is not in the list. Only the finished key and value become strings of their own. The line they came from will be gone soon.
- `split_setting` returns a small struct in a `std::optional`. "This line is not a setting" is an answer, not a crash.
- `std::getline(file, serial, '\0')` reads up to a zero byte and not up to a newline. The kernel ends this text with a zero. Without that detail the zero would become the last character of your topic.
- `valid_device_id` is the rule from module 17's topic table. It is checked here, at the start, and not at the first `publish`.

## Run it

```text
pi@sentinel:~/course/code $ cmake -S m20-device-architecture -B build/m20
pi@sentinel:~/course/code $ cmake --build build/m20 -j2
pi@sentinel:~/course/code $ printf 'device_id = sentinel-01\nbroker=localhost\n' > /tmp/a.conf
pi@sentinel:~/course/code $ printf '  port =  1883  \r\nurl = http://x/?a=b\n' >> /tmp/a.conf
pi@sentinel:~/course/code $ ./build/m20/who_am_i /tmp/a.conf
[device_id] = [sentinel-01]
[broker] = [localhost]
[port] = [1883]
[url] = [http://x/?a=b]
I am sentinel-01 (from the settings)
I report to sentinel/sentinel-01/telemetry
```

The square brackets are there on purpose. They make leftover spaces visible.

Now a file without a name:

```text
$ printf 'broker = localhost\n' > /tmp/b.conf
$ ./build/m20/who_am_i /tmp/b.conf
[broker] = [localhost]
I am pi-ab12cd34 (from the chip)
I report to sentinel/pi-ab12cd34/telemetry
```

This output used a stand-in file for the serial number (the program takes one as a second argument, for a PC without a serial number). On the Pi you see your own eight digits. Compare them with `tail -3 /proc/cpuinfo`.

And a name that would break the topics:

```text
$ printf 'device_id = Green House\n' > /tmp/c.conf
$ ./build/m20/who_am_i /tmp/c.conf
[device_id] = [Green House]
who_am_i: device id 'Green House' is not usable in a topic
```

> **On the bench:** Write the last eight digits of your Pi's serial number on a sticker, and put it on the case. When three identical boxes lie on the table, you will be glad.

## Check yourself

1. `port = 88e3` is in the file. The program's default is 8883. What should happen, and why not the default?

<details><summary>Answer</summary>The program should stop with a message that names <code>port</code> and the value. The author wanted something specific, and we did not understand it. Using the default would hide the mistake until the device is far away.</details>

2. You build a second device by copying the SD card. Which names in the table exist twice now?

<details><summary>Answer</summary>The host name, the machine id and the <code>device_id</code> from the settings file. All of them are stored on the card. The MAC addresses and the serial number belong to the hardware.</details>

3. Our demo skips a line without `=`. What is wrong with that for a real device?

<details><summary>Answer</summary>A typing mistake such as <code>broker localhost</code> would be ignored in silence. In the lab, such a line is an error with a line number.</details>

## Recap

- One program for all devices; everything that differs is in a settings file.
- Absent means default. Wrong means stop, at the start, with a clear message.
- What is stored on the card gets copied with the card. The processor's serial number does not.

The device now knows who it is. Next it needs to know, at every moment, what it is doing.
