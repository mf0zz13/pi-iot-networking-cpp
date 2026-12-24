# Wake me when there is work: condition variables

**Where we are.** In lesson 2 you learned to share data safely with a mutex. Now two threads work hand in hand: one reads the sensor, the other does something with the reading. The second has to wait until there is a reading. The mutex alone cannot express that.

## Three ways to wait for a letter

You expect a letter. You can stand at the mailbox and open it again and again. You can look once an hour. Or the mailbox has a bell, and you sleep until it rings.

`demos/three_ways_to_wait.cpp` tries all three. One thread waits for a flag that another sets after 530 ms. It measures how late the news arrives, and how much processor time the waiting used up.

```text
pi@sentinel:~/course/code $ ./build/m12/three_ways_to_wait
                      late ms   processor ms
ask all the time         0.01        322.61
ask every 100 ms        70.44          0.09
condition variable       0.05          0.07
```

This is a run on a PC; repeat it on the Pi. The first way is quick, and wastes a whole core on doing nothing. On the Pi that also means heat. The second is cheap but late. The third is both quick and cheap.

> **Key term — condition variable:** the bell. A thread can sleep on it with `wait()`, and other threads wake it with `notify_one()` or `notify_all()`. It holds no data itself. The data, and the mutex that guards it, are yours.

## How the bell works, exactly

The sleeping thread must let go of the mutex, or nobody could put anything in the box. But if it unlocked first and went to sleep second, the bell could ring in between, unheard. So `wait` does both in one step:

```text
changed.wait(lock, condition)

  lock is held
      |
      v
  condition true? --yes--> return, lock is still held
      | no                          ^
      v                             |
  unlock AND sleep (one step)       |
      |                             |
  ...somebody notifies...           |
      v                             |
  lock again ---> check again ------+
```

Why check again after waking up? There are two reasons. Another thread may have been quicker and emptied the box before you got the lock. And a condition variable is allowed to wake up without any notification at all, a **spurious wakeup**. So a wakeup means "look again", never "it is there". The second argument of `wait` is a lambda with the condition, and `wait` does the checking for you.

`wait` needs a lock that can be unlocked and locked again on the way. `std::lock_guard` cannot do that. `std::unique_lock` can, and otherwise works the same way.

## See it in C++

A mailbox with room for one reading. The thread that fills it is called the **producer**, the one that empties it the **consumer**.

```cpp
// A mailbox with room for one reading. The sensor thread fills it, the main thread empties it.
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>

#include "nk/bench.hpp"

using namespace std::chrono_literals;

class Mailbox {
 public:
  void put(nk::Reading reading) {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return !slot_; });   // sleep until the box is empty
    slot_ = std::move(reading);
    changed_.notify_all();
  }

  nk::Reading take() {
    std::unique_lock lock(mutex_);
    changed_.wait(lock, [this] { return slot_.has_value(); });   // sleep until there is mail
    nk::Reading reading = std::move(*slot_);
    slot_.reset();
    changed_.notify_all();
    return reading;
  }

 private:
  std::mutex mutex_;                     // guards slot_
  std::optional<nk::Reading> slot_;
  std::condition_variable changed_;      // "slot_ is different now, look again"
};

int main() {
  constexpr int kReadings = 5;
  nk::Bench bench = nk::open_bench();
  Mailbox box;

  std::jthread sensor([&bench, &box] {   // the producer
    for (int i = 0; i < kReadings; ++i) {
      std::this_thread::sleep_for(500ms);
      box.put(bench.temperature->read());
    }
  });

  for (int i = 0; i < kReadings; ++i) {  // the consumer: this thread
    const nk::Reading reading = box.take();
    std::cout << reading.metric << " " << reading.value << " " << reading.unit << std::endl;
  }
}
```

- `put` waits while the box is full; `take` waits while it is empty. Both conditions depend on `slot_`, so both sides use the same mutex.
- After every change there is a `notify_all()`. A change without a notification is a bug: the other side goes on sleeping, although its condition has become true.
- The lambda passed to `wait` runs while the lock is held. It may read `slot_` safely.
- `take` moves the reading out and resets the slot, all under one lock. Two consumers could never get the same reading.
- The public functions hide the mutex. `main` cannot forget to lock, because it never sees a lock. Build your shared objects like this.
- Only the sensor thread uses `bench.temperature`. The reading changes hands; the sensor does not.

## Run it

```text
pi@sentinel:~/course/code $ NK_SIM=1 ./build/m12/mailbox
temperature 21 C
temperature 21.2091 C
temperature 21.4158 C
temperature 21.618 C
temperature 21.8135 C
```

One line appears every half second. This run used the simulated sensor. Without `NK_SIM=1` you see your own sensor's values.

> **On the bench:** Run it with the TMP102 and put a finger on the sensor. Then add `std::this_thread::sleep_for(2s);` to the consumer's loop. The producer now has to wait in `put()`, and the readings come at the consumer's pace.
>
> They are also **old**. After a few rounds, each reading is about 3.5 seconds old when it is printed. The producer measured it half a second after the box was last emptied, and then stood in `put()` for 1.5 seconds. After that the reading lay in the box for another 2 seconds. A box or queue that is always full hands out the past.

## Room for more than one

With room for one, a slow consumer stops the producer almost at once. With more room, short delays do not matter. The usual form is a queue: producers add at the back, consumers take from the front.

How much room? Never "as much as needed". If producers are faster than consumers for long enough, an unlimited queue fills the memory. A queue with a fixed **capacity** makes producers wait instead. You choose the number, and with it you choose what happens on a bad day.

> **Pi 4B limit:** A Pi may have only 1 or 2 GB of memory and usually no big swap space to hide in. When memory runs out, the kernel kills a process, probably yours. So every queue in this course has a capacity.

## How does a waiting thread learn that it is over?

`mailbox` ends because both sides know the number 5. A server does not know how many readings will come. A thread that sleeps in `wait` cannot look at a flag. Somebody has to wake it. The recipe has three parts:

1. A `bool closed`, guarded by the same mutex as the data.
2. The condition in every `wait` becomes "there is data **or** it is closed".
3. Whoever closes sets the flag under the lock, then calls `notify_all()`.

`notify_one()` wakes one sleeping thread. That is enough when you add one item and any one of them can handle it. The end concerns everybody, so there it must be `notify_all()`.

After a wakeup the thread has to find out which of the two reasons was the true one. If something is still in the queue, should it be handled or thrown away? That is a decision, and in the lab you will make it: finish the work first, then stop.

> **Coming from C#:** This is `Monitor.Wait` and `Monitor.PulseAll`, with two differences. C# requires you to hold the lock when you pulse; C++ allows a notification with or without it. The change to the data itself always needs the lock. And what you build in the lab, C# has ready-made: `BlockingCollection<T>` with `CompleteAdding()`. C++ has no such class in its standard library.

> **Common mistake:** `if (!slot_) changed_.wait(lock);`, without the condition as an argument. It works in most runs. Then one day two consumers wake up for one letter, and the second one opens an empty box.

## Check yourself

1. Why does `wait` have to unlock the mutex and fall asleep in one step?
<details><summary>Answer</summary>Otherwise the notification could come after the unlock and before the sleep. Nobody would hear it, and the thread would sleep on although there is work.</details>

2. You delete `changed_.notify_all()` from `take()`. What happens to `mailbox`?
<details><summary>Answer</summary>If the producer is already asleep in <code>put()</code> because the box is full, nobody wakes it. The program can hang for ever. If the consumer is always quicker, you may not notice.</details>

3. Three consumers sleep. One item is added and `notify_one()` is called. Who gets the item?
<details><summary>Answer</summary>Any one of them, or a fourth thread that happens to call <code>take</code> just then. That is why the condition is checked again.</details>

## Recap

- A condition variable lets a thread sleep until another one changes something, without wasting time or processor.
- The pattern: lock, `wait` with a condition, change the data, notify.
- Queues need a capacity and a way to say "closed".

Now threads can wait for each other. In the next lesson they do so in a circle, and nobody ever moves again.
