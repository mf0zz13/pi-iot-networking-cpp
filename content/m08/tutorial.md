# Tutorial: the temperature desk

You are going to build `temp_desk`, a server that hands out temperature readings. A visitor connects with `nc`, presses Enter and gets a reading. The LEDs show what the desk is doing, and the button closes it. At the end your laptop is the visitor.

You need the breadboard from modules 03 and 05, two SSH windows and about 40 minutes. The user `pi` may use the LEDs, the button and the sensor through the groups `gpio` and `i2c`, so nothing here needs `sudo`.

**No breadboard at hand?** Put `NK_SIM=1` in front of the command, as in `NK_SIM=1 ./temp_desk`. LED changes then appear as text, such as `[green] ON`. The outputs below were recorded that way, with the LED lines left out until step 5. On the Pi your temperatures and port numbers will differ.

## Step 1: Open the desk for one visitor

**Goal:** a server that greets one visitor and ends.

Work in your own folder, as in earlier modules, and create `temp_desk.cpp`:

```text
pi@sentinel:~ $ mkdir -p ~/bench && cd ~/bench
pi@sentinel:~/bench $ nano temp_desk.cpp
```

```cpp
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>

#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd open_desk(const std::string& bind_address, std::uint16_t port) {
  nk::UniqueFd listener(::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0));
  if (!listener) nk::throw_errno("socket");
  const int on = 1;
  if (::setsockopt(listener.get(), SOL_SOCKET, SO_REUSEADDR, &on, sizeof on) < 0) {
    nk::throw_errno("SO_REUSEADDR");
  }
  sockaddr_in address{};
  address.sin_family = AF_INET;
  address.sin_port = htons(port);
  if (::inet_pton(AF_INET, bind_address.c_str(), &address.sin_addr) != 1) {
    throw std::invalid_argument(bind_address + " is not an IPv4 address");
  }
  if (::bind(listener.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0) {
    nk::throw_errno("bind " + bind_address);
  }
  if (::listen(listener.get(), 8) < 0) nk::throw_errno("listen");
  return listener;
}

void say(int fd, const std::string& text) { nk::send_all(fd, nk::as_bytes(text)); }

int main() {
  try {
    const std::string bind_address = "127.0.0.1";
    const std::uint16_t port = 5080;
    const nk::UniqueFd listener = open_desk(bind_address, port);
    std::cout << "desk open on " << bind_address << ":" << port << std::endl;

    nk::SocketAddress peer;
    peer.length = sizeof peer.storage;
    const nk::UniqueFd visitor(::accept4(listener.get(),
                                         reinterpret_cast<sockaddr*>(&peer.storage),
                                         &peer.length, SOCK_CLOEXEC));
    if (!visitor) nk::throw_errno("accept");
    std::cout << peer.to_string() << " arrived" << std::endl;
    say(visitor.get(), "Hello.\n");
  } catch (const std::exception& problem) {
    std::cerr << "temp_desk: " << problem.what() << "\n";
    return 1;
  }
}
```

**Run it.** The `-I` option tells the compiler where your library's headers are. In window 1:

```text
$ g++ -std=c++20 -Wall -Wextra -Wpedantic -g \
      -I ~/course/code/netkit/include temp_desk.cpp -o temp_desk
$ ./temp_desk
desk open on 127.0.0.1:5080
```

In window 2:

```text
$ nc 127.0.0.1 5080
Hello.
```

**What you should see.** Window 1 prints `127.0.0.1:48902 arrived` and the program ends. So does `nc`, because the server closed the conversation.

**Why.** `open_desk` is lessons 1, 3 and 4 in one function: socket, option, bind, listen. One line is new. `inet_pton` turns text into the four address bytes and returns 1 if it worked. Without that check, a typing mistake in the address would leave zeros in the struct. Zeros mean `0.0.0.0`, and a mistake would open the desk to everybody. When something goes wrong, a network program should end up *closed*.

## Step 2: Stay open

**Goal:** serve one visitor after another.

In `main`, wrap everything from `nk::SocketAddress peer;` to `say(…)` in an endless loop:

```cpp
    while (true) {
      nk::SocketAddress peer;
      peer.length = sizeof peer.storage;
      const nk::UniqueFd visitor(::accept4(listener.get(),
                                           reinterpret_cast<sockaddr*>(&peer.storage),
                                           &peer.length, SOCK_CLOEXEC));
      if (!visitor) nk::throw_errno("accept");
      std::cout << peer.to_string() << " arrived" << std::endl;
      say(visitor.get(), "Hello.\n");
    }
```

**Run it.** Build with the same `g++` line and start it again. Visit twice from window 2.

**What you should see:**

```text
desk open on 127.0.0.1:5080
127.0.0.1:48904 arrived
127.0.0.1:48908 arrived
```

Stop it with Ctrl-C and start it again at once. It works, although each visit has left a TIME_WAIT note: that is `SO_REUSEADDR` doing its job.

**Why.** `visitor` is declared inside the loop, so its destructor hangs up at the end of every round. `listener` is outside and stays. You need no `close()` anywhere.

## Step 3: Hand out readings

**Goal:** every Enter gives a fresh reading.

Add four headers: `<array>`, `<iomanip>`, `<sstream>` and `"nk/bench.hpp"`. Then put two functions above `main`:

```cpp
std::string reading_text(nk::Bench& bench) {
  const nk::Reading reading = bench.temperature->read();
  std::ostringstream text;
  text << reading.metric << ' ' << std::fixed << std::setprecision(1) << reading.value << ' '
       << reading.unit << '\n';
  return text.str();
}

void serve_visitor(int fd, nk::Bench& bench) {
  say(fd, "Temperature desk. Press Enter for a reading, Ctrl-C to leave.\n");
  std::array<std::uint8_t, 64> buffer;
  while (nk::recv_some(fd, buffer) > 0) say(fd, reading_text(bench));
}
```

`std::ostringstream` works like `std::cout`, but it collects the text in a string. `std::fixed` with `std::setprecision(1)` means one digit after the point.

In `main`, open the bench before the listener:

```cpp
    nk::Bench bench = nk::open_bench();
```

and replace the line that says hello:

```cpp
      serve_visitor(visitor.get(), bench);
      std::cout << peer.to_string() << " left" << std::endl;
```

**Run it.** Connect with `nc 127.0.0.1 5080` and press Enter twice. Hold a finger on the sensor between the two.

**What you should see** in window 2:

```text
Temperature desk. Press Enter for a reading, Ctrl-C to leave.

temperature 21.0 C

temperature 21.2 C
```

The empty lines are your own Enter key. After Ctrl-C, window 1 says that the visitor `left`.

**Why.** `recv_some` returns 0 when the visitor hangs up, and that ends the loop. We do not look at *what* arrived. Anything counts as "one more reading, please". That is a deliberate shortcut. TCP delivers a stream, so two presses of Enter that arrive together earn a single reading. In the lab you will read whole lines instead.

## Step 4: Survive a rude visitor

**Goal:** no visitor can stop the desk.

First break it. With the server from step 3 running, enter this in window 2:

```text
$ bash -c 'exec 3<>/dev/tcp/127.0.0.1/5080; sleep 1'
```

`bash` can open a TCP connection as descriptor 3. This visitor never reads the greeting and leaves while it is still unread. The Pi's kernel then does not say goodbye politely. It breaks the connection. Window 1:

```text
desk open on 127.0.0.1:5080
127.0.0.1:51978 arrived
temp_desk: recv: Connection reset by peer
```

The whole server is gone, because of one visitor. `recv_some` threw, nobody caught it near the visit, and `main` ended. Repair it in two places. Limit the silence at the top of `serve_visitor`:

```cpp
  nk::set_io_timeout(fd, 10s);
```

For `10s` add `#include <chrono>` and, below the includes, `using namespace std::chrono_literals;`. Then give each visit its own `try` in `main`:

```cpp
      try {
        serve_visitor(visitor.get(), bench);
        std::cout << peer.to_string() << " left" << std::endl;
      } catch (const std::exception& problem) {
        std::cout << peer.to_string() << " dropped: " << problem.what() << std::endl;
      }
```

**Run it.** Send the rude visitor again. Then connect with `nc` and wait ten seconds without typing.

**What you should see:**

```text
127.0.0.1:54906 arrived
127.0.0.1:54906 dropped: recv: Connection reset by peer
127.0.0.1:54914 arrived
127.0.0.1:54914 dropped: recv: Resource temporarily unavailable
```

**Why.** Where you put the `try` decides who suffers. Inside the loop, an error costs one visit. The `accept4` call stays outside this inner `try`: if the listener itself is broken, looping on would only repeat the error for ever.

These messages go to the terminal and not to a file. Strangers decide how many there are, and an SD card wears out with every write. Never let strangers write to your card.

## Step 5: Lights and a closing button

**Goal:** the bench shows the state of the desk, and the button closes it.

| LED | GPIO | Meaning here |
|---|---|---|
| green | 22 | free |
| yellow | 27 | serving somebody |
| red | 17 | the last visit went wrong |

At the top of the loop, before `accept4`:

```cpp
      bench.yellow->set(false);
      bench.green->set(true);
```

After the check of `visitor`:

```cpp
      bench.green->set(false);
      bench.yellow->set(true);
```

After `serve_visitor(…)`, inside the `try`, add `bench.red->set(false);`. As the first line in the `catch`, add `bench.red->set(true);`. Last, at the very top of `serve_visitor`:

```cpp
  if (bench.button->pressed()) {
    say(fd, "The desk is closed.\n");
    return;
  }
```

**Run it.** Send the rude visitor, then a polite one, and watch the LEDs. Then hold the button (GPIO 23) down while you connect.

**What you should see.** Expected on the Pi: green while idle, yellow during a visit, red after the rude visitor until the next good visit has *ended*. With the button held, `nc` prints `The desk is closed.` and ends. In simulation the rude visitor looks like this:

```text
[green] ON
[green] off
[yellow] ON
127.0.0.1:55740 arrived
[red] ON
127.0.0.1:55740 dropped: recv: Connection reset by peer
[yellow] off
[green] ON
```

**Why.** The program asks the button once, when a visitor arrives. A visitor who is already at the desk keeps getting readings, whatever you do with the button. The button is a protection that no message from the network can override. Whoever wants to press it must stand in the room. Physical access is a strong form of permission, and many devices use it for exactly that reason.

## Step 6: Let the laptop in

**Goal:** choose the bind address when you start the program.

Change the first lines of `main`:

```cpp
int main(int argc, char** argv) {
  try {
    const std::string bind_address = argc > 1 ? argv[1] : "127.0.0.1";
    const auto port = static_cast<std::uint16_t>(argc > 2 ? std::stoi(argv[2]) : 5080);
```

> **Safety:** The next command lets everybody on your network read the temperature and occupy the desk. There is no password and no encryption until module 16. Do it at home, never forward the port in your router, and stop the program afterwards.

**Run it.** Find the Pi's address with `hostname -I`, then:

```text
pi@sentinel:~/bench $ ./temp_desk 0.0.0.0
desk open on 0.0.0.0:5080
```

On the laptop: `nc 192.168.1.50 5080`, with your Pi's address. On Windows, enable the optional feature "Telnet Client" and use `telnet 192.168.1.50 5080`.

**What you should see.** The laptop gets readings from your breadboard, and window 1 shows the laptop's address. Now let the laptop stay connected and connect from window 2 as well. The second visitor gets no greeting. The yellow LED tells you why. It is the queue from lesson 5.

**Why.** The default remains loopback, so opening the desk is a decision and never an accident. Stop the server with Ctrl-C when you are done.

Compare your file with `m08-tcp-servers/tutorial/temp_desk.cpp` if something differs. In the lab you turn the socket part into a reusable header and build a server that takes real commands.
