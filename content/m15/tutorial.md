# Tutorial: pi_page, your breadboard in a browser

You are going to build `pi_page`, a web server on your own event loop. People get a page with the temperature and three buttons. Programs get the same facts as JSON. At the end you switch an LED with your phone.

| Request | Answer |
|---|---|
| `GET /` | the page |
| `GET /api/status` | LEDs, button and temperature as JSON |
| `POST /leds/red/on` | switches an LED; also `yellow`, `green`, and `off` |

You need the circuit from modules 03 and 05 and about 45 minutes. No `sudo`: your user is in the groups `gpio` and `i2c`, and ports above 1023 need no special rights.

**One decision before we start.** This server gives one answer per connection and then closes it. It also ignores bodies. That keeps the parsing down to lines, and `LineDecoder` from module 09 does the rest. The lab removes both restrictions.

> **Safety:** `pi_page` has no password and no encryption. Anyone who can reach it can read the page and switch the LEDs, and anyone on the same network can read along. Use it on your home network only, and never set up port forwarding for it on your router. Module 16 adds encryption. Until step 6, the server listens on `127.0.0.1` alone.

**Without the breadboard:** put `NK_SIM=1` in front of the command. LED changes then appear as lines such as `[red] ON`.

## Step 1: The same answer for everyone

**Goal:** a server on the loop that recognises the end of a request.

Create `~/bench/pi_page.cpp`:

```cpp
// The breadboard as a web page, and as an API for programs. No password, no encryption: for
// your home network only.
//   pi_page [bind-address] [port]        default: 127.0.0.1 8080
#include <sys/epoll.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/connection.hpp"
#include "nk/event_loop.hpp"
#include "nk/framing.hpp"
#include "nk/nonblocking.hpp"
#include "nk/signals.hpp"
#include "nk/tcp_server.hpp"
#include "nk/timer.hpp"

using namespace std::chrono_literals;

struct Answer {
  std::string status;           // "200 OK"
  std::string type;             // Content-Type
  std::string body;
  std::string extra{};          // more header lines, each with its \r\n
};

struct Visitor {
  std::shared_ptr<nk::Connection> connection;
  nk::LineDecoder lines{};      // from module 09: at most 4096 bytes per line
  std::string request_line{};   // empty until it has arrived
};

class PiPage {
 public:
  PiPage(nk::EventLoop& loop, nk::Bench& bench, const std::string& address, std::uint16_t port)
      : loop_(loop), bench_(bench), listener_(nk::tcp_listen(port, address)) {
    nk::set_nonblocking(listener_.get());
    loop_.add(listener_.get(), EPOLLIN, [this](std::uint32_t) { welcome(); });
  }

 private:
  // ---- visitors ------------------------------------------------------------------------------

  void welcome() {
    try {
      nk::Accepted accepted = nk::tcp_accept(listener_.get());
      const int fd = accepted.fd.get();
      auto connection = nk::Connection::create(
          loop_, std::move(accepted.fd),
          [this](nk::Connection& c, nk::ByteView data) { receive(c, data); },
          [this](nk::Connection& c) { visitors_.erase(c.fd()); });
      visitors_.emplace(fd, Visitor{std::move(connection)});
    } catch (const std::system_error& problem) {
      if (problem.code().value() != EAGAIN) throw;   // EAGAIN: the visitor left before we looked
    }
  }

  void receive(nk::Connection& connection, nk::ByteView data) {
    Visitor& visitor = visitors_.at(connection.fd());
    try {
      visitor.lines.feed(data);
      while (const auto line = visitor.lines.next()) {
        if (visitor.request_line.empty()) {
          visitor.request_line = *line;
        } else if (line->empty()) {
          reply(connection, handle(visitor.request_line));
          return;   // the visitor may be gone by now, so do not touch it again
        }
        // Every other line is a header. This server needs none of them.
      }
    } catch (const nk::ParseError& problem) {
      std::cout << "refused: " << problem.what() << std::endl;
      reply(connection, {"400 Bad Request", "text/plain", "I do not understand that.\n"});
    }
  }

  void reply(nk::Connection& connection, const Answer& answer) {
    connection.send(nk::as_bytes("HTTP/1.1 " + answer.status + "\r\n" +
                                 "Content-Type: " + answer.type + "\r\n" +
                                 "Content-Length: " + std::to_string(answer.body.size()) + "\r\n" +
                                 "Connection: close\r\n" + answer.extra + "\r\n" + answer.body));
    connection.close_after_flush();
  }

  // ---- requests ------------------------------------------------------------------------------

  Answer handle(const std::string& request_line) {
    std::cout << request_line << std::endl;
    return {"200 OK", "text/plain", "Hello from the loop\n"};
  }

  nk::EventLoop& loop_;
  nk::Bench& bench_;
  nk::UniqueFd listener_;
  std::map<int, Visitor> visitors_;
};

int main(int argc, char** argv) {
  try {
    const std::string address = argc > 1 ? argv[1] : "127.0.0.1";
    const auto port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 8080);
    nk::SignalFd signals({SIGINT, SIGTERM});
    nk::Bench bench = nk::open_bench();
    nk::EventLoop loop;
    PiPage server(loop, bench, address, port);
    loop.add(signals.fd(), EPOLLIN, [&](std::uint32_t) {
      if (signals.read_signal()) loop.stop();
    });
    std::cout << "pi_page on http://" << address << ":" << port << "/" << std::endl;
    loop.run();
    std::cout << "bye" << std::endl;
  } catch (const std::exception& problem) {
    std::cerr << "pi_page: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it:**

```text
pi@sentinel:~/bench $ g++ -std=c++20 -Wall -Wextra -Wpedantic -g \
    -I ~/course/code/netkit/include pi_page.cpp -o pi_page
pi@sentinel:~/bench $ ./pi_page
pi_page on http://127.0.0.1:8080/
```

In a second SSH window:

```text
$ curl -i http://127.0.0.1:8080/anything
HTTP/1.1 200 OK
Content-Type: text/plain
Content-Length: 20
Connection: close

Hello from the loop
```

**Why.** `Connection` is your class from module 13. `send` never waits: what the kernel does not take at once stays in the connection's buffer. `close_after_flush` closes as soon as that buffer is empty. Three places deserve a second look.

- **`receive` is a small state machine.** An empty `request_line` means "waiting for the start line". After that, every line is a header until the empty one comes. The headers are read and forgotten.
- **`return` right after `reply`.** `reply` closes the connection. If everything could be sent at once, `on_close` runs immediately and erases the `Visitor` from the map, together with the `lines` that our loop is reading from. One more round would use memory that no longer exists.
- **`catch` inside `receive`.** `LineDecoder` throws when a line is longer than 4096 bytes. If that exception left the handler, it would end the loop and with it the service for everybody.

## Step 2: Routes, and facts for programs

**Goal:** `/api/status` answers with JSON. Everything else gets an honest error.

A timer measures once a second. Add this to the end of the constructor:

```cpp
    loop_.add(timer_.fd(), EPOLLIN, [this](std::uint32_t) {
      timer_.acknowledge();
      every_second();
    });
    measure();
    timer_.arm(1s, 1s);
```

Add two members, so that the end of the class looks like this:

```cpp
  nk::EventLoop& loop_;
  nk::Bench& bench_;
  nk::UniqueFd listener_;
  nk::TimerFd timer_;                    // new
  std::map<int, Visitor> visitors_;
  std::optional<double> temperature_;    // new
};
```

The constructor's list with `loop_(loop)` stays as it is. Both new members can start without arguments: a timer that is not armed, and a temperature that is not known yet.

Replace `handle`:

```cpp
  Answer handle(const std::string& request_line) {
    std::istringstream words(request_line);
    std::string method, target, version, more;
    words >> method >> target >> version;
    if (!version.starts_with("HTTP/1.") || words >> more) throw nk::ParseError("bad request line");
    std::cout << method << " " << target << std::endl;

    if (target == "/api/status") {
      if (method != "GET") return wrong_method("GET");
      return {"200 OK", "application/json", status_json()};
    }
    return {"404 Not Found", "text/plain", "There is nothing here.\n"};
  }
```

And add these functions below it:

```cpp
  static Answer wrong_method(const std::string& allowed) {
    return {"405 Method Not Allowed", "text/plain", "Use " + allowed + ".\n",
            "Allow: " + allowed + "\r\n"};
  }

  std::string temperature_text() const {
    if (!temperature_) return "null";
    std::ostringstream text;
    text << std::fixed << std::setprecision(1) << *temperature_;
    return text.str();
  }

  // All of this text is our own. Text from outside would have to be escaped: see lesson 5.
  std::string status_json() const {
    const auto word = [](bool value) { return value ? "true" : "false"; };
    std::ostringstream json;
    json << "{\"red\":" << word(bench_.red->get()) << ",\"yellow\":" << word(bench_.yellow->get())
         << ",\"green\":" << word(bench_.green->get())
         << ",\"button\":" << word(bench_.button->pressed())
         << ",\"temperature\":" << temperature_text() << "}\n";
    return json.str();
  }

  void every_second() { measure(); }

  void measure() {
    try {
      temperature_ = bench_.temperature->read().value;
    } catch (const std::exception& problem) {   // a loose wire must not stop the server
      std::cerr << "sensor: " << problem.what() << "\n";
      temperature_.reset();
    }
  }
```

**Run it:** compile, start, and ask three times:

```text
$ curl http://127.0.0.1:8080/api/status
{"red":false,"yellow":false,"green":false,"button":false,"temperature":21.0}
$ curl -X DELETE http://127.0.0.1:8080/api/status
Use GET.
$ curl http://127.0.0.1:8080/lamp
There is nothing here.
```

Add `-i` to see the codes 405 and 404. Then hold the button on the breadboard down and ask for the status again: `"button":true`.

**Why.** A request never touches the temperature sensor. It gets the value of the last measurement. The TMP102 has a fresh value only about four times a second, and while the I2C bus is busy, the whole loop stands still. With the timer, a hundred visitors cost no more measurements than one. If the sensor fails, the page says so and the server lives on.

The JSON is glued together, which lesson 5 warned about. Here it is safe, because every piece is our own text or a number. No character comes from outside.

## Step 3: Switch an LED

**Goal:** `POST /leds/red/on` reaches the breadboard.

Put this function in front of `temperature_text`:

```cpp
  nk::OutputPin* find_led(const std::string& colour) {
    if (colour == "red") return bench_.red.get();
    if (colour == "yellow") return bench_.yellow.get();
    if (colour == "green") return bench_.green.get();
    return nullptr;
  }
```

And this block in front of the last `return` in `handle`, the one with the 404:

```cpp
    if (target.starts_with("/leds/")) {
      const std::string rest = target.substr(6);              // "red/on"
      const std::size_t slash = rest.find('/');
      nk::OutputPin* const led = find_led(rest.substr(0, slash));
      const std::string wanted = slash == std::string::npos ? "" : rest.substr(slash + 1);
      if (led != nullptr && (wanted == "on" || wanted == "off")) {
        if (method != "POST") return wrong_method("POST");
        led->set(wanted == "on");
        // "Done. Now look over there": the browser loads the page again.
        return {"303 See Other", "text/plain", "", "Location: /\r\n"};
      }
    }
```

**Run it:**

```text
$ curl -i -X POST http://127.0.0.1:8080/leds/red/on
HTTP/1.1 303 See Other
Content-Type: text/plain
Content-Length: 0
Connection: close
Location: /
```

The red LED is on. Now try it with the wrong method:

```text
$ curl http://127.0.0.1:8080/leds/red/off
Use POST.
```

The LED stays on.

**Why.** A `GET` must not change anything, so a link or a curious browser cannot switch your LED. `303 See Other` with a `Location` header means "done, now fetch that page". You will see in the next step what it is good for.

A purist would write `PUT /leds/red` with the state in the body. HTML forms can only send `GET` and `POST`, so this page puts the state into the address. "On" and "off" are still states and not a toggle, so a repeated request does no harm. The lab builds the `PUT` version.

## Step 4: A page for people

**Goal:** something to look at.

In `handle`, replace the block for `/api/status`:

```cpp
    if (target == "/" || target == "/api/status") {
      if (method != "GET") return wrong_method("GET");
      if (target == "/") return {"200 OK", "text/html; charset=utf-8", page()};
      return {"200 OK", "application/json", status_json()};
    }
```

Add `page` in front of `every_second`:

```cpp
  std::string page() {
    std::string html = R"(<!doctype html>
<html lang="en">
<head>
<title>Sentinel</title>
<meta name="viewport" content="width=device-width">
<meta http-equiv="refresh" content="5">
</head>
<body>
<h1>Sentinel</h1>
)";
    html += "<p>Temperature: " + (temperature_ ? temperature_text() + " &deg;C" : "unknown") + "</p>\n";
    html += std::string("<p>Button: ") + (bench_.button->pressed() ? "pressed" : "up") + "</p>\n";
    for (const std::string colour : {"red", "yellow", "green"}) {
      const bool on = find_led(colour)->get();
      html += "<form method=\"post\" action=\"/leds/" + colour + (on ? "/off" : "/on") + "\">" +
              colour + " is " + (on ? "on" : "off") + " <button>switch " + (on ? "off" : "on") +
              "</button></form>\n";
    }
    return html + "</body>\n</html>\n";
  }
```

**Run it** and look at it from your laptop. The server still listens on loopback only, so use an SSH tunnel as in module 08. On the laptop:

```text
ssh -L 8080:127.0.0.1:8080 pi@sentinel.local
```

Then open `http://127.0.0.1:8080/` in the laptop's browser. You should see the temperature, the state of the button, and three lines with a button each. Click one, and the LED on the breadboard changes.

**Why.** `R"( … )"` is a raw string: everything between the parentheses is taken as it stands, quotation marks and line ends included. Each LED is a small form whose button sends a `POST` to the address in `action`. The server answers 303, and the browser fetches `/` again and shows the new state. Without the 303, the browser would stay on the answer to the `POST`, and pressing "reload" would offer to send it once more.

`http-equiv="refresh"` makes the browser reload the page every five seconds. That is crude, and it needs no JavaScript.

## Step 5: Visitors who never finish

**Goal:** a stranger who connects and says nothing cannot occupy the server.

Browsers do this without bad intentions: some open a spare connection in case they need it. Three limits, below the `using namespace` line:

```cpp
using Clock = std::chrono::steady_clock;

constexpr std::size_t max_visitors = 32;
constexpr int max_lines = 64;
constexpr auto max_wait = 10s;
```

Two more fields at the end of `Visitor`:

```cpp
  int line_count = 0;
  Clock::time_point arrived = Clock::now();
```

In `welcome`, directly after `tcp_accept`:

```cpp
      if (visitors_.size() >= max_visitors) return;   // full: `accepted` closes itself
```

In `receive`, as the first line inside the `while` loop:

```cpp
        if (++visitor.line_count > max_lines) throw nk::ParseError("too many headers");
```

And the new `every_second`:

```cpp
  void every_second() {
    measure();
    // Collect first, close later: close() erases from the map that we are walking through.
    std::vector<std::shared_ptr<nk::Connection>> late;
    for (const auto& [fd, visitor] : visitors_) {
      if (Clock::now() - visitor.arrived > max_wait) late.push_back(visitor.connection);
    }
    for (const auto& connection : late) connection->close();
  }
```

**Run it.** The option `-d` tells `nc` not to read from the keyboard. `time` shows how long it was tolerated:

```text
$ time nc -d 127.0.0.1 8080

real    0m10.682s
```

**Why.** The limits together give a number for the worst case: 32 visitors, at most 64 lines each, at most 4096 bytes per line. Per visitor, only the request line and one unfinished line are stored, and one read brings at most 16 KiB. So the server's buffers stay below 1 MB. That is a figure you can defend on any Pi 4B.

The loop over `visitors_` only collects. `close()` erases the entry from the very map we are walking through, and that would pull the ground from under the loop. So the closing happens afterwards, over a separate list.

## Step 6: Open the door, a little

**Goal:** your phone switches the LED.

In `main`, in front of the line that prints the address:

```cpp
    if (address != "127.0.0.1") {
      std::cout << "WARNING: no password, no encryption. Home network only.\n";
    }
```

**Run it:**

```text
$ ./pi_page 0.0.0.0
WARNING: no password, no encryption. Home network only.
pi_page on http://0.0.0.0:8080/
```

Connect your phone to the same Wi-Fi and open `http://sentinel.local:8080/`. If the phone does not find the name, use the Pi's address from `ip -br addr`. Press the button on the breadboard and wait for the page to refresh. Then press a button on the page and watch the breadboard.

**Why.** The default stays `127.0.0.1`. Whoever wants to open the server has to say so, and is reminded of what it means. There is one more risk that you may not expect. Any web page that you open at home could contain a form that posts to your Pi, and your own browser would send it. With LEDs that is a prank. With a door lock it would be a disaster, and that is why real devices check who is asking.

Stop the server with Ctrl-C when you are done. It prints `bye`, because `SignalFd` from module 14 turned Ctrl-C into one more event.

## What you built

A web server of about 240 lines, on a loop you wrote yourself. It serves many visitors with one thread, survives silence and nonsense, and says no in the right words. The finished version is in `m15-http-json/tutorial/pi_page.cpp`.

It cannot read a body, it ignores every header, and it hangs up after each answer. The lab builds the parser that does all three properly.
