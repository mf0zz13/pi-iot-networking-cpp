# Handing over: moves, and what they leave behind

**Where we are.** The guard from lessons 2 and 3 closes its file on every way out, but it can't pass the file on. A function can build a guard directly for its caller, and that is all. A function that opens a file, checks it and then wants to hand it over is stuck. This lesson shows what handing over means in C++, with types that can do it already. In lesson 5 you teach it to a class of your own.

## Why there must not be a copy

If you say nothing, the compiler writes a copy operation for your class that copies each member. For the guard, that would be the number:

```text
FdGuard a(3);        a: [3]
FdGuard b = a;       a: [3]   b: [3]     one open file
}                    ~b closes 3, then ~a closes 3 again
```

This is the stale number from lesson 1, made automatically. No clever copy helps either: two objects can't both be the only one responsible. So an owner forbids copying:

```cpp
FdGuard(const FdGuard&) = delete;             // no: FdGuard b = a;
FdGuard& operator=(const FdGuard&) = delete;  // no: b = a;
```

These are the two lines you have seen in the guard. The first is the **copy constructor**, which makes a new object from an old one. The second is **copy assignment**, which overwrites an object that exists already. `= delete` turns every use into a compiler error. A bug that needed months to show itself now stops the build.

## The ticket changes hands

Back to the cloakroom. I don't copy my ticket for you; I give you **mine**. Now you can collect the coat, and my pocket is empty. One coat, one ticket, a new holder.

> **Key term — move:** an operation that hands what one object owns to another object. The source is left without it.

You write it like this:

```cpp
std::unique_ptr<int> second = std::move(first);
```

> **Key term — std::move:** moves nothing by itself. It marks an object: "you may take the content of this one". The taking is done by the new object's constructor, or by an assignment.

Why do you have to say it? Because `first` has a name, and you could use it again on the next line. C++ takes nothing from an object with a name unless you allow it. There are two cases in which you don't write `std::move`:

- **The object has no name,** such as the result of a function call. Nobody could use it afterwards. Often there is not even a move: with `return FdGuard(open(…));` the guard is built directly in the caller's variable. So this line compiles for our guard as it is.
- **`return file;` with a local variable.** The compiler knows that `file` ends here, and hands it over by itself. For that the class needs a move operation. Our guard has none, and the compiler refuses.

## A ready-made owner: std::unique_ptr

`std::unique_ptr<T>`, from `<memory>`, owns one object of type `T` on the heap. It is the standard library's version of our guard:

| You write | It means |
|---|---|
| `auto p = std::make_unique<int>(48200);` | make an `int` on the heap; `p` is its owner |
| `*p`, or `p->name()` for a class | reach the object |
| `if (p)` | does `p` own something? |
| `std::unique_ptr<int> p;` | an owner that owns nothing yet |

Its destructor frees the object. It can't be copied, only moved. In modern C++ you hardly ever write `new` or `delete` yourself.

When would you want one object on the heap? When it may or may not exist, when it has to outlive the function that made it, or when its exact type is only known while the program runs. The tutorial uses the first case, and module 03 the last.

## What is left behind?

After a move the source still exists, and its destructor will still run. What is in it depends on the type. `demos/moved_from.cpp` tries three:

```cpp
// What is left behind after a move? It depends on the type.
#include <iostream>
#include <memory>
#include <string>
#include <utility>

int main() {
  // One int on the heap, with exactly one owner.
  std::unique_ptr<int> first = std::make_unique<int>(48200);
  std::unique_ptr<int> second = std::move(first);  // the owner changes
  std::cout << "unique_ptr: first is " << (first ? "full" : "empty") << ", second holds "
            << *second << "\n";

  std::string text = "a log line that is too long to fit inside the string object";
  const std::string copied = text;            // two sets of characters
  const std::string moved = std::move(text);  // one set, handed over
  std::cout << "string:     copied has " << copied.size() << " characters, moved has "
            << moved.size() << "\n";
  text = "new content";  // a moved-from object may be given a new value
  std::cout << "string:     text can be used again: " << text << "\n";

  int fd = 3;
  const int taken = std::move(fd);  // an int has nothing to hand over, so it is copied
  std::cout << "int:        fd is still " << fd << ", taken is " << taken << "\n";
  const int exchanged = std::exchange(fd, -1);  // returns the old value, stores the new one
  std::cout << "int:        fd is now " << fd << ", exchanged is " << exchanged << "\n";
  return 0;
}
```

## Run it

```text
pi@sentinel:~/course/code $ ./build/m02/moved_from
unique_ptr: first is empty, second holds 48200
string:     copied has 59 characters, moved has 59
string:     text can be used again: new content
int:        fd is still 3, taken is 3
int:        fd is now -1, exchanged is 3
```

| Type | The source after a move |
|---|---|
| `std::unique_ptr` | guaranteed empty |
| `std::string`, `std::vector` | usable, but nobody promises what is in it; often nothing |
| `int` | **unchanged**: there is nothing to hand over, so it is copied |

Two things are always allowed with such an object: let it end, or give it a new value. Don't read it, unless its type promises what you will find.

The last row is the one to remember, because **a descriptor is an int**. `std::move(fd)` looks like a handover and is a copy. Both sides then hold 3. You have to empty the source yourself, and there is a helper for it, from `<utility>`:

> **Key term — std::exchange(x, value):** stores `value` in `x` and returns what was in `x` before. With `std::exchange(fd, -1)`, one side gets the number and the other is empty, in a single step.

> **Common mistake:** Using an object after moving from it. The compiler does **not** stop you: the program is built, and works with a hollow object. Once you have handed `x` on, don't rely on what is in it, unless its type promises something.

> **Coming from C#:** C# has no such state. Its assignment passes a reference around, and the object stays whole. The nearest thing is a disposed object that somebody still has a variable for.

> **On the bench:** Does the safety cost memory? Copy the demo with `cp m02-systems-cpp/demos/moved_from.cpp ~/bench` (after `mkdir -p ~/bench`, if the folder is gone), add the line `std::cout << sizeof first << "\n";` before the `return`, and compile it with `g++ -std=c++20 ~/bench/moved_from.cpp -o ~/bench/moved_from`. The last line of `~/bench/moved_from` is 8. A bare pointer takes 8 bytes on the Pi as well.

## Check yourself

1. After `second = std::move(first)`, does the destructor of `first` still run?

<details><summary>Answer</summary>Yes, at the end of its block, as always. A move does not end the life of the source. Here <code>first</code> is empty by then, because <code>unique_ptr</code> promises that, and its destructor has nothing to do. So the empty state has to be harmless.</details>

2. `int a = 5; int b = std::move(a);`. What is `a` now?

<details><summary>Answer</summary>Still 5. An int has nothing to hand over, so it is copied.</details>

3. A function ends with `return std::make_unique<int>(7);`. Why is there no `std::move`?

<details><summary>Answer</summary>The result of <code>make_unique</code> has no name, so there is nothing that you would have to give up. C++ builds it directly in the caller's variable.</details>

## Recap

- An owner deletes its copy operations, so that there is exactly one owner.
- `std::move(x)` allows taking. The source goes on existing, and what it holds depends on the type.
- Moving an `int` copies it. `std::exchange(fd, -1)` really hands it over.

`std::unique_ptr` can travel because somebody wrote two functions for it. Next you write these two for a class of your own.
