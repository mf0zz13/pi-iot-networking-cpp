# What a thread costs, and why four can be better than forty

**Where we are.** In lesson 1 each client got its own thread, and the slow client lost its power over the others. You have since learned to share data, to wait and to avoid deadlocks. But in that server the *clients* decide how many threads your Pi has to run. Before we judge that, we measure.

## Measure, do not guess

"Threads are expensive" and "threads are cheap" are both easy to say. `demos/thread_cost.cpp` asks the machine four questions:

| Question | How it is measured |
|---|---|
| What does starting a thread cost? | start and join 5000 threads that do nothing |
| What does a mutex cost? | lock and unlock a free one, a million times |
| What does a handover cost? | wake a sleeping thread and wait for its answer, 20,000 times |
| How much memory does a waiting thread need? | start 200, and read `/proc/self/status` before and after |

```text
$ ./build/m12/thread_cost
cores: 2
start and join a thread:      68.49 us
lock and unlock a free mutex: 0.04 us
wake a thread, get a reply:   31.90 us
memory per waiting thread:    8196 KiB reserved, 8 KiB used
```

**These numbers come from a PC with two cores, not from a Pi.** They also change from run to run: the next one said 73.62 and 19.38 µs. Get your own:

```text
pi@sentinel:~/course/code $ cmake -S m12-threads -B build/m12
pi@sentinel:~/course/code $ cmake --build build/m12 -j2
pi@sentinel:~/course/code $ ./build/m12/thread_cost
```

Expect longer times on the Pi, and the same order: mutex far below handover, handover below start. Write your four numbers down. Here is how to read them:

- **Starting** costs tens of microseconds. For one client that stays for minutes, this is nothing. For a tiny job of one microsecond, you would pay far more for the thread than for the work.
- **A free mutex** is nearly free. Do not avoid locks because of their price. What costs time is waiting for a lock that someone else holds.
- **Memory** has two numbers. Each thread *reserves* 8 MiB of addresses for its stack. Linux hands out real memory only when a page is touched, and a waiting thread touches little. In addition, the kernel keeps some memory of its own for each thread, which this number does not show.

So a hundred waiting threads are no problem for a Pi. The trouble starts elsewhere: nobody set the limit at a hundred. A program error in a client, or a visitor with bad intentions, opens thousands of connections. Then starting a thread fails at some point, in the middle of your server.

## More threads, more speed?

That depends on what the threads do. `crew_sizes` gives 16 jobs to crews of different sizes. One kind of job waits 50 ms, as if for a client. The other calculates.

```cpp
// 16 jobs, done by crews of different sizes. Jobs that wait and jobs that calculate behave
// very differently.
#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <iostream>
#include <thread>
#include <vector>

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

constexpr int kJobs = 16;

void waiting_job() { std::this_thread::sleep_for(50ms); }   // like waiting for a client

void calculating_job() {                                    // like compressing a file
  volatile std::uint32_t result = 1;   // volatile: the compiler must not skip the work
  for (int i = 0; i < 10'000'000; ++i) result = result * 1664525u + 1013904223u;
}

// Starts `size` threads. Each one takes the next job number until none is left.
double run_crew(int size, const std::function<void()>& job) {
  const auto start = Clock::now();
  std::atomic<int> next = 0;
  {
    std::vector<std::jthread> crew;
    for (int i = 0; i < size; ++i) {
      crew.emplace_back([&next, &job] {
        while (next++ < kJobs) job();   // next++ gives every job to exactly one thread
      });
    }
  }
  const std::chrono::duration<double, std::milli> took = Clock::now() - start;
  return took.count();
}

int main() {
  std::cout << "cores: " << std::thread::hardware_concurrency() << ", jobs: " << kJobs << "\n"
            << "threads   waiting ms   calculating ms\n"
            << std::fixed << std::setprecision(0);
  for (const int size : {1, 2, 4, 8, 16}) {
    std::cout << std::setw(7) << size << std::setw(13) << run_crew(size, waiting_job)
              << std::setw(17) << run_crew(size, calculating_job) << std::endl;
  }
}
```

- `next++` on an atomic hands out each number exactly once. That is all the coordination this crew needs, because the list of jobs is known in advance.
- `volatile` has nothing to do with threads here. Nobody uses `result`, so an optimising compiler may leave out the whole loop, and we would measure nothing. `volatile` tells it that every read and write of `result` must really happen. Lesson 2's warning stands: it does not protect shared data.
- `std::thread::hardware_concurrency()`, known from module 01, asks the system how many threads can run at the same moment. On the Pi 4B it says 4.

```text
$ ./build/m12/crew_sizes
cores: 2, jobs: 16
threads   waiting ms   calculating ms
      1          802              273
      2          402              170
      4          201              111
      8          101              118
     16           51              113
```

This is the PC again. The left column halves with every doubling, far beyond the number of cores. Waiting needs no core. The right column stops improving early: once every core is busy, more threads only take turns.

> **Pi 4B limit:** Four cores. For jobs that calculate, expect the right column to stop improving at about 4 threads. For jobs that wait, such as serving clients, more than four make sense. Four busy cores also heat the Pi, and from 80 °C it slows itself down. Watch `/sys/class/thermal/thermal_zone0/temp` while `crew_sizes` runs.

## A fixed crew with a queue

The way out is to set the number yourself. Start a few threads once, and let them share the work:

```text
                    queue, capacity 8
 accept loop        +---+---+---+---+        worker 1
 (producer) ------> | j | j | j |   | -----> worker 2
 submit(job)        +---+---+---+---+        worker 3
 waits if full                               worker 4
```

> **Key term — thread pool:** a fixed number of threads, the workers, that take jobs from one shared queue. A worker that has finished a job takes the next one.

It is the crew from `crew_sizes`, with one change: the jobs are not known in advance. So the workers need lesson 3's tools to wait for them. A job is a `std::function<void()>` from module 02: something you can call later, without arguments.

| | One thread per client | Pool of 4, queue of 8 |
|---|---|---|
| Who sets the number of threads? | the clients | you |
| A new client costs | a thread start | a place in the queue |
| When too many come | more and more threads | the rest wait their turn |
| 4 silent clients | no problem | all workers are taken |

When the queue is full, `submit` waits, so the accept loop pauses. New clients then line up in the kernel's backlog, which you know from module 08. Nothing overflows on the Pi, and that was the goal.

Let us count, for 4 workers and a queue of 8, with 20 silent clients. Four are with the workers and eight in the queue. The accept loop has accepted one more and stands in `submit` with it. That makes 13 accepted connections. We counted the server's descriptors, and it was 13. The other seven wait in the backlog.

Three details matter when you write the pool and its jobs:

**A job must not end its worker.** An exception that leaves a thread ends the program (lesson 1). So the worker catches whatever a job throws, reports it, and takes the next job.

**A `std::function` can be copied, a `UniqueFd` cannot.** If you move a `UniqueFd` into the lambda, the compiler refuses: `std::function target must be copy-constructible`. The way around it is to send the bare number, and to give it an owner again at once:

```cpp
const int fd = client.fd.release();     // now nobody owns it
pool.submit([fd] {
  const nk::UniqueFd owner(fd);         // first line: owned again
  serve(owner.get());
});
```

`release()` is needed because `client` is destroyed at the end of the loop's body and would close the descriptor under the worker's hands. Between the two lines nobody owns the number. If the pool refuses the job, you have to close it yourself.

When does a pool refuse? Not when it is full: then `submit` waits. Our `submit` returns `false` only after the pool has been shut down. From then on no job will ever run again, so an accept loop has no reason to go on, and it returns.

**A pool can fail while it is being built.** Suppose three of four workers have started, and the system refuses the fourth. `std::jthread`'s constructor throws, and the exception leaves the pool's constructor. You know the rule from module 02: the destructor of an object that was never completely built does not run, but its finished members are destroyed. So `~ThreadPool` does not run, and the vector of threads is destroyed. That joins three workers who sleep and wait for jobs. They would sleep for ever, and so would you. The constructor must therefore tell them first that nothing will come:

```cpp
try {
  // start the workers
} catch (...) {     // whatever it was
  jobs_.close();    // the workers wake up, see the end and leave
  throw;            // pass the same exception on
}
```

`throw;` without a value is only allowed while an exception is being handled. It sends on the one that was caught, unchanged.

> **Coming from C#:** `Task.Run` also uses a pool, but that one adds threads when jobs block for long. Ours never grows. And with `await socket.ReceiveAsync()` a C# server gives its thread back while it waits. In our pool, a worker that waits in `recv_some` is taken. Four silent clients occupy a pool of four completely, with nothing in the code that looks wrong.

> **Common mistake:** Submitting a job from inside a job, and waiting for its result. If all workers do that, none is left to run the new jobs. It is a deadlock without any mutex of yours.

## The limit of this idea

A pool turns "one slow client blocks everyone" into "four slow clients block everyone". Together with a timeout, that is good enough for a handful of clients in your own home. But the waits add up, because a client's time limit starts only when a worker takes it. Take 2 workers, a limit of 5 seconds and 5 silent clients in front of you. The first two are thrown out after 5 seconds, the next two after 10. At that moment the fifth and you get a worker each. We measured 9.9 seconds. It is not enough for a hundred sensors that report once a minute and are silent in between. Module 13 solves that with a different idea: one thread that never waits for a single client.

> **On the bench:** Run `./build/m12/crew_sizes` on the Pi and mark the row where the right column stops improving. Is it the number of cores? Read the processor's temperature before and after the run, with `cputemp` from module 01.

## Check yourself

1. A pool has 4 workers and a queue of 8. All workers are busy for an hour. How many further jobs can be submitted before `submit` waits?
<details><summary>Answer</summary>Eight. The ninth waits until a worker takes a job out of the queue.</details>

2. You calculate checksums of files that are already in memory, on the Pi. How many threads?
<details><summary>Answer</summary>About four, one per core. More only take turns.</details>

3. `thread_cost` reports 8196 KiB reserved per thread. Do 200 threads need 1.6 GB of the Pi's memory?
<details><summary>Answer</summary>No. Those are reserved addresses. The memory really used was about 8 KiB per thread in our run, plus some in the kernel.</details>

## Recap

- Threads cost microseconds to start and little memory while they wait. Uncontrolled numbers are the danger, not the single thread.
- Waiting jobs profit from many threads; calculating jobs only up to the number of cores.
- A pool has a fixed crew and a queue with a capacity: you set the limits, not the clients.

In the tutorial you put four threads to work on one breadboard. After that, in the lab, you build the queue and the pool yourself.
