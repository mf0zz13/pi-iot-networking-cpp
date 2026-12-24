# Who keeps the client alive?

**Where we are.** In lesson 3 a function was destroyed while it was running, and the loop protected it with a copy. A client is more than a function. It is an object with a descriptor, a buffer and handlers of its own. You cannot save it by copying it. In module 02 you learned to have one owner for everything. Here that rule meets a case in which it breaks down.

## Sawing off the branch

A client sits in the server's map, in a `std::unique_ptr`. One owner, as it should be. The client types `quit`. Its object handles the line, finds that the visit is over, and tells the server. The server erases the client from the map.

Look at the order of events. The client's own function is *still running*. It called the server, the server destroyed it, and now the call returns ... into an object that no longer exists. Somebody saws off the branch they are sitting on. The fall comes one line later.

```text
 client->on_line("quit")
   close()
     on_close_(5)
       clients.erase(5)
         ~Client            <- the object dies here
     return
   return
   ++lines_                 <- and here we use it
```

Here is the bug as a program, `demos/vanishing_client.cpp`:

```cpp
// BROKEN ON PURPOSE. A client object is destroyed while one of its own functions is running.
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <utility>

class Client {
 public:
  using CloseHandler = std::function<void(int)>;

  Client(int number, CloseHandler on_close) : number_(number), on_close_(std::move(on_close)) {}
  ~Client() { std::cout << "  ~Client " << number_ << ": this object is gone" << std::endl; }

  void on_line(const std::string& line) {
    std::cout << "client " << number_ << " says " << line << std::endl;
    if (line == "quit") close();
    ++lines_;   // (2) ... and we come back here, into an object that no longer exists
    std::cout << "  lines so far: " << lines_ << std::endl;
  }

  void close() { on_close_(number_); }

 private:
  int number_;
  int lines_ = 0;
  CloseHandler on_close_;
};

int main() {
  std::map<int, std::unique_ptr<Client>> clients;   // the server owns its clients
  for (const int number : {5, 6}) {
    clients[number] = std::make_unique<Client>(number, [&clients](int gone) {
      clients.erase(gone);   // (1) the unique_ptr goes, and the Client with it
    });
  }
  clients.at(5)->on_line("hello");
  clients.at(5)->on_line("quit");
  std::cout << clients.size() << " client left" << std::endl;
}
```

Run it:

```text
pi@sentinel:~/course/code $ ./build/m13/vanishing_client
client 5 says hello
  lines so far: 1
client 5 says quit
  ~Client 5: this object is gone
  lines so far: 6
1 client left
  ~Client 6: this object is gone
```

No crash. Two lines were spoken, and the program reports 6. (Yours may show another number.) The memory had been given back, something else had been written into it, and we added one to that. In a server the same mistake may show up hours later, in a place that has nothing to do with it.

AddressSanitizer from module 01 finds it at once. Build a second copy with the checkers on:

```text
$ cmake -S m13-epoll -B build/m13-san -DSAN=ON
$ cmake --build build/m13-san -j2
$ ./build/m13-san/vanishing_client
...
  ~Client 5: this object is gone
==12572==ERROR: AddressSanitizer: heap-use-after-free ...
READ of size 4 at 0x504000000014 thread T0
    #0 ... in Client::on_line(...)
```

Further down, under `freed by thread T0 here`, the report walks the path from the picture: `Client::close()`, the lambda in `main`, the map, the destructor.

> **Coming from C#:** This cannot happen there. The garbage collector keeps an object as long as anybody can reach it, and a running method can reach its `this`. In C++ a running member function keeps nothing alive.

You could repair this one function by moving `++lines_` above `close()`. The next line that somebody adds at the bottom would bring the bug back. We want the object to stay alive for as long as anybody *uses* it.

## Shared ownership

> **Key term — std::shared_ptr:** a pointer to a heap object with a counter next to it. Every copy of the pointer adds one, and every pointer that disappears takes one away. At zero the object is destroyed.

Think of a meeting room with a light. Whoever comes in is counted, and whoever leaves is counted. The last one out switches off the light. Nobody needs to know in advance who that will be.

| | `unique_ptr` | `shared_ptr` |
|---|---|---|
| owners | exactly one | as many as there are copies |
| copy it | forbidden | allowed: one more share |
| object destroyed | with its one owner | with the *last* share |
| cost | none | a counter, changed on each copy |
| create it | `std::make_unique<T>(...)` | `std::make_shared<T>(...)` |

Take `unique_ptr` as long as one owner will do. Take `shared_ptr` when you truly cannot say who finishes last. The map or the running function: that is such a case.

So the map holds `shared_ptr`s, and `on_line` takes a share of its own for as long as it runs. But how? Inside a member function we have `this`, which is a bare pointer. This would be wrong:

```cpp
std::shared_ptr<Client> self(this);   // WRONG: a second counter for the same object
```

It creates a *new* counter that starts at one and knows nothing of the map's counter. Two counters reach zero, and the object is destroyed twice. We need a share that belongs to the *existing* counter. The standard library can give us one:

> **Key term — enable_shared_from_this:** a base class that lets an object find its own counter. After `class Client : public std::enable_shared_from_this<Client>`, a member function may call `shared_from_this()` and gets one more share.

Why does the class name itself in the angle brackets? The base class is a template, like `std::vector<int>`: the brackets tell it which type to work with. `shared_from_this()` has to return a `shared_ptr<Client>`, and a base class cannot know who inherits from it. So `Client` tells it. Write `public`, too. Without it the base class never learns about the counter.

One condition: a `shared_ptr` must already own the object. In the constructor there is none yet, and `shared_from_this()` throws `std::bad_weak_ptr`. The same happens if the object sits on the stack.

## See it in C++

`demos/shared_client.cpp` is the same program, repaired:

```cpp
// The same client, repaired: whoever still needs the object holds a share of it.
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <utility>

class Client : public std::enable_shared_from_this<Client> {
 public:
  using CloseHandler = std::function<void(int)>;

  Client(int number, CloseHandler on_close) : number_(number), on_close_(std::move(on_close)) {}
  ~Client() { std::cout << "  ~Client " << number_ << std::endl; }

  void on_line(const std::string& line) {
    const std::shared_ptr<Client> self = shared_from_this();   // our own share, until we return
    std::cout << "client " << number_ << " says " << line << ", owners: " << self.use_count() << std::endl;
    if (line == "quit") close();
    ++lines_;   // safe: `self` keeps this object alive
    std::cout << "  lines so far: " << lines_ << ", owners: " << self.use_count() << std::endl;
  }

  void close() { on_close_(number_); }

 private:
  int number_;
  int lines_ = 0;
  CloseHandler on_close_;
};

int main() {
  std::map<int, std::shared_ptr<Client>> clients;
  for (const int number : {5, 6}) {
    clients[number] = std::make_shared<Client>(number, [&clients](int gone) { clients.erase(gone); });
  }
  const std::weak_ptr<Client> watcher = clients.at(5);   // looks, but does not own

  clients.at(5)->on_line("hello");
  clients.at(5)->on_line("quit");
  std::cout << "client 5 is " << (watcher.expired() ? "gone" : "still there") << std::endl;

  // An event loop can be the owner: a stored handler that captures the shared_ptr is a share.
  std::function<void()> stored = [client = clients.at(6)] { client->on_line("from the loop"); };
  clients.clear();
  std::cout << "map is empty, the stored handler still works:" << std::endl;
  stored();
  stored = nullptr;   // the loop forgets the handler, and the last share goes with it
  std::cout << "end of main" << std::endl;
}
```

```text
$ ./build/m13/shared_client
client 5 says hello, owners: 2
  lines so far: 1, owners: 2
client 5 says quit, owners: 2
  lines so far: 2, owners: 1
  ~Client 5
client 5 is gone
map is empty, the stored handler still works:
client 6 says from the loop, owners: 2
  lines so far: 1, owners: 2
  ~Client 6
end of main
```

Compare the two runs. `~Client 5` now comes *after* `lines so far: 2`, and the number is right. While `on_line` runs there are two owners: the map and `self`. `quit` removes the map's share, and one is left. When the function returns, `self` goes, the counter reaches zero, and the object is destroyed at a moment when nobody uses it.

## The loop as the owner

Look at the end of `main`. The lambda captures the `shared_ptr` by value: `[client = clients.at(6)]`. A lambda is an object, and its captures are its members. **Whoever stores the lambda owns a share.**

That is the pattern for our server:

```text
 EventLoop
   entries:  fd 8 -> handler [connection]
                                  |
                                  v  a share
                              Connection
                                fd, buffer, on_data, on_close

 loop.remove(8) -> handler destroyed -> share gone
```

As long as the descriptor is in the loop, the connection lives. When it is removed, nothing holds it any more. You do not have to keep a list of clients, unless you want to talk to them all.

And it solves trap 1 from lesson 3 in a better way than copying. If the loop stores each handler in a `shared_ptr<Handler>`, it can take a second share before the call: `const std::shared_ptr<Handler> handler = entry.handler;`, then `(*handler)(events);`. The handler may remove itself. The loop's local share keeps it alive until the call is over. Nothing is copied except one pointer.

## The circle that never ends

Shares have one weakness. Suppose the connection's own `on_data` lambda captures the `shared_ptr` of *that same* connection:

```text
 Connection --owns--> on_data --owns a share of--+
     ^                                           |
     +-------------------------------------------+
```

The object keeps its handler, and the handler keeps the object. The counter never reaches zero, and the memory is never given back. A device that runs for months leaks one connection per visitor.

That is why netkit's handlers get the connection as a *parameter*: `[](nk::Connection& c, nk::ByteView data) { ... }`. A reference is a loan for the duration of the call. No share is needed.

If you want to remember an object without keeping it alive, there is a third pointer:

> **Key term — std::weak_ptr:** it looks at a shared object without counting as an owner. `expired()` says whether the object is gone. `lock()` returns a `shared_ptr`, or an empty one if it is too late.

In the demo, `watcher` is one. Lesson 6 and the lab's tests use it to check that connections really disappear.

> **Pi 4B limit:** A share costs a few bytes and a counter, which is nothing compared with a network packet. A leak is what costs. With 1 or 2 GB of memory and months without a restart, one lost connection object with a full 64 KiB buffer per minute eats 90 MB a day.

> **Common mistake:** Making everything a `shared_ptr` "to be safe". Then nobody can say any more when a socket is closed. In netkit, `Connection` is shared, for the reason you have just seen. Everything else has one owner.

> **On the bench:** Copy `mini_loop.cpp` from lesson 3 and let the button's handler sign off after the third press: capture `&loop`, and call `loop.remove(bench.button->fd())` when `presses` reaches 3. The fourth press does nothing. Then answer: when the handler removes itself, what keeps its captures alive until the end of the call?

## Check yourself

1. A lambda in the loop holds the only `shared_ptr` to a connection. A handler of this connection calls `loop.remove(fd)`. Is the connection destroyed immediately?

<details><summary>Answer</summary>Not immediately if the loop holds a share of the running handler: that handler holds the captured <code>shared_ptr</code>. It is destroyed after the handler returns. If <code>remove</code> is called from outside the loop, it is destroyed at once.</details>

2. Why is `std::shared_ptr<Client> self(this)` wrong, although it compiles?

<details><summary>Answer</summary>It starts a second counter for the same object. Each counter destroys the object when it reaches zero, so it is destroyed twice.</details>

3. What does `use_count()` show if two maps and one stored lambda hold the same client?

<details><summary>Answer</summary>3. The counter does not care what kind of owner it is.</details>

## Recap

- A member function does not keep its object alive. Code that may lead to its own destruction needs a share.
- `shared_from_this()` gives an object a share of itself. A lambda that captures a `shared_ptr` is an owner too.
- An object that owns a handler that owns the object is a leak. Pass a reference instead.

You now know how a connection stays alive. One question from lesson 1 is still open: what happens to the bytes that the kernel did not take?
