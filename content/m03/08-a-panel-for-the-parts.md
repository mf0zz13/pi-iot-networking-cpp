# A panel between the program and its parts: interfaces

**Where we are.** You can switch an LED (lesson 4) and wait for a button (lessons 6 and 7), each with raw `ioctl` calls. A program built like that has the pins baked in. It runs on your Pi, with your breadboard, and nowhere else. To check it, somebody has to sit there and look at the lights. This lesson separates *what* a program wants from *who* does it.

## The flight simulator

Pilots practise engine failures in a simulator. The cockpit is the same: same levers, same displays. Only what is behind the panel differs. That works because the pilot deals with the panel, and never with the engine directly.

We need such a panel for our parts. The program holds on to the panel. Behind it there is either a real pin or a pretend one.

## An interface in C++

What does a program need from a lamp? To switch it. This is the whole panel:

```cpp
struct Lamp {
  virtual ~Lamp() = default;
  virtual void set(bool on) = 0;
};
```

> **Key term — virtual function:** a function whose version is chosen while the program runs, by the object that is really there, and not by the type written in the code.

> **Key term — interface:** a class with only such functions and no code of its own. `= 0` means: "I have no version of this; every class built on me must bring one." You can't create a `Lamp` itself.

A class that fills in the panel **inherits** from it, with `: public Lamp`, and marks its functions with `override`. Wherever a `Lamp&` is wanted, you may then hand in such an object.

```text
              flash(Lamp& lamp, int times)
                       |
           knows only  v
        +-----------------------------+
        |            Lamp             |   the panel
        +------+---------------+------+
               |               |
          ScreenLamp      CountingLamp
               |               |
          the terminal      a number
```

## See it in C++

`demos/panel.cpp` has one function and two very different lamps. No pins yet:

```cpp
// One function, two very different lamps. The function knows only the panel between them.
#include <iostream>
#include <memory>

// The panel: what a lamp can be asked to do. No word about how.
struct Lamp {
  virtual ~Lamp() = default;
  virtual void set(bool on) = 0;
};

class ScreenLamp : public Lamp {
 public:
  ~ScreenLamp() override { std::cout << "  (the screen lamp is put away)\n"; }
  void set(bool on) override { std::cout << (on ? "  (*)\n" : "  ( )\n"); }
};

class CountingLamp : public Lamp {
 public:
  void set(bool) override { ++calls_; }
  int calls() const { return calls_; }

 private:
  int calls_ = 0;
};

// Written once. It needs nothing but the panel, and never asks which lamp is behind it.
void flash(Lamp& lamp, int times) {
  for (int i = 0; i < times; ++i) {
    lamp.set(true);
    lamp.set(false);
  }
}

int main() {
  std::cout << "on the screen:\n";
  const std::unique_ptr<Lamp> lamp = std::make_unique<ScreenLamp>();
  flash(*lamp, 2);

  CountingLamp counter;
  flash(counter, 1000);
  std::cout << "counted: " << counter.calls() << " calls\n";
  return 0;
}
```

- `flash` is compiled once. The line `lamp.set(true)` runs different code for each lamp.
- `std::unique_ptr<Lamp>` owns "some lamp". This is the third use of `unique_ptr` that module 02 promised: the exact type is only known while the program runs.
- `CountingLamp` has one function more than the panel, `calls()`. `flash` can't see it. `main` can, because it knows the real type.
- `void set(bool)` has a parameter without a name, because this version doesn't look at it.

## Run it

```text
pi@sentinel:~/course/code $ ./build/m03/panel
on the screen:
  (*)
  ( )
  (*)
  ( )
counted: 2000 calls
  (the screen lamp is put away)
```

One function did both jobs. And look at the second one: `CountingLamp` found out in no time how often `flash` switches a lamp. On the breadboard you would have to count 2000 changes by eye.

## Three words that catch mistakes

Try each change in your own copy. The messages are shortened here.

```text
pi@sentinel:~/course/code $ mkdir -p ~/bench
pi@sentinel:~/course/code $ cp m03-gpio/demos/panel.cpp ~/bench
pi@sentinel:~/course/code $ nano ~/bench/panel.cpp
pi@sentinel:~/course/code $ g++ -std=c++20 ~/bench/panel.cpp -o ~/bench/panel
```

**`override`.** Write `Set` with a capital S in `ScreenLamp`. Now it is another function, which nobody asked for:

```text
panel.cpp:14:8: error: ‘void ScreenLamp::Set(bool)’ marked
  ‘override’, but does not override
```

**`= 0`.** Add the line `Lamp plain;` to `main`. There is nothing to create, only a list of wishes:

```text
panel.cpp:40:8: error: cannot declare variable ‘plain’ to be of
  abstract type ‘Lamp’
```

You get the same kind of error for `void flash(Lamp lamp, …)` without the `&`. A panel can't be copied. Pass it by reference, or through a pointer.

**`virtual` before the destructor.** This one is different, because nobody warns you. Take the word away in `Lamp`, and the word `override` behind `~ScreenLamp()` too. The program compiles without a warning, and the last line of the output is missing:

```text
counted: 2000 calls
```

The `unique_ptr` only knows that it owns a `Lamp`. Without `virtual` it ran the destructor of `Lamp`, and `~ScreenLamp` never happened. C++ calls this undefined behaviour. If `ScreenLamp` owned a descriptor, that would now be a leak. **Remember:** every interface gets the line `virtual ~Name() = default;`.

> **Coming from C#:** `Lamp` is what you know as `interface ILamp`. Two differences. A C++ interface needs the virtual destructor, because objects end at a line you can point to, and the right destructor has to run there. And you must write `&` or use a pointer; in C# every class variable is a reference anyway.

## The panels of our board

The library has two interfaces, one for each kind of part. For an LED:

```cpp
struct OutputPin {
  virtual ~OutputPin() = default;
  virtual void set(bool on) = 0;
  virtual bool get() const = 0;
};
```

For the button there is `InputPin`. It makes three promises:

| Function | Promise |
|---|---|
| `bool pressed()` | the state right now |
| `int fd() const` | a descriptor that `poll` can watch |
| `std::optional<EdgeEvent> read_event()` | the next edge, or `nullopt` if none waits. **It never waits itself** |

`EdgeEvent` has two fields: `pressed` (true for down, false for up) and `timestamp_ns`.

Nothing in these lines mentions a pull-up, a mask, or the kernel. Two classes in the library, `GpioOutput` and `GpioInput`, know all that. `nk::GpioInput button(23);` makes the request that you have built up over three lessons, with 5 ms of debouncing. Everybody else sees `pressed`.

> **Pi 4B limit:** The Pi has one breadboard, and only one program at a time can own a pin. Code that knows only the panel doesn't have to queue for it: most of your program runs, and can be tested, on any computer.

> **On the bench:** Nothing to press today. Look at `./build/m03/led_walk` again, though. `nk::GpioOutput led(wire.gpio)` *is* an `OutputPin`. You could hand that LED to any function that takes an `OutputPin&`.

## Check yourself

1. You write `void set(bool on) const override` in a class built on `OutputPin`. The compiler refuses. Why is that good?

<details><summary>Answer</summary><code>OutputPin</code> has <code>set(bool)</code> without <code>const</code>, so yours is a different function. <code>override</code> tells you so at the line where you made the mistake.</details>

2. `flash` gets a `CountingLamp`. Can it call `lamp.calls()`?

<details><summary>Answer</summary>No. It knows only the panel, and <code>calls</code> isn't on it. That is the point: a function that uses nothing but the panel works with every lamp, also with one that somebody writes next year.</details>

3. Why does `InputPin` promise a descriptor, and not a function `wait()`?

<details><summary>Answer</summary>With a descriptor, the caller decides how long to wait, and later even for what else. <code>poll</code> can watch the button and other things at once. A <code>wait()</code> would keep the program busy with the button alone.</details>

## Recap

- An interface says what can be asked, and not how it is done. Functions take it by reference.
- `override` catches spelling mistakes. The virtual destructor makes sure that the right clean-up runs.
- The board has two panels: `OutputPin` for the LEDs and `InputPin` for the button.

Behind each panel there is room for a second part, one that isn't real. For an LED that is easy. A button that `poll` can watch, without a button, takes a trick.
