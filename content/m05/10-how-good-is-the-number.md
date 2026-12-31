# How good is the number?

**Where we are.** `bench.temperature->read().value` is the same line for every bench (lesson 9), and on a warm desk it may give you `23.3125`. Four decimal places look like great precision. This lesson asks what they are worth, and what you gain from asking more than once. The answers decide how the thermometer in the tutorial works.

## A clock that is five minutes fast

A clock in a hallway is five minutes fast. It has a hand for the seconds. Can you catch a train with it? No: it is wrong by 300 seconds, however finely it counts. Can you time an egg with it? Perfectly. Its error is the same at the beginning and at the end.

Sensors have the same two properties, and they have nothing to do with each other:

> **Key term — resolution:** the smallest step that a sensor can show. For the TMP102 it is 0.0625 °C.

> **Key term — accuracy:** how far the number may be from the truth. For the TMP102, the datasheet names half a degree as typical and 2 degrees as the limit, from −25 to 85 °C.

| You want to say | It depends on | The TMP102 |
|---|---|---|
| "It is 23.3 degrees" | accuracy | perhaps; it may be 22.8 as well |
| "It is 0.3 degrees warmer than at noon" | resolution, and an error that has stayed the same | very likely: that is nearly five steps |
| "This room is warmer than that one" (two sensors) | accuracy, twice | only if the difference is large |

The error of one sensor usually stays much the same for hours. So in a *comparison with itself* it nearly drops out. That is experience, and no promise in the datasheet: the number may tremble by a step, and the error may move when the temperature moves far. So a change of one step proves little, and a change of several steps proves a lot. **Trust changes more than absolute values.**

And the chip measures itself: its own temperature, warmed by the breakout, by the air, by the Pi beside it and by your fingers. The place of the sensor often matters more than all digits after the point.

## Many samples, one answer

A real sensor trembles a little. If the true temperature lies between two steps, the last step may flip to and fro: 21.0, 21.0625, 21.0. The average of several samples lies in between, and it jumps about less than a single sample. That is **averaging**. It makes a number *steadier*. It has two limits.

**It needs new measurements.** After power-up, the TMP102 measures four times per second. It does that by itself, whether you ask or not, and register 0 keeps the latest value:

```text
 new value    0          250        500        750 ms
              |          |          |          |
 register 0   |  21.0    | 21.0625  |  21.0    |
 you ask         a    b     c      d e
```

`a` and `b` get the same measurement, although much time lies between them. `d` and `e` get two different ones, although they follow each other closely. What counts is whether an update lies in between:

**If you never leave more than 250 ms between two questions: different measurements = updates between your first and your last question, plus one.**

With longer pauses, every question gets a new measurement, and you miss the ones in between. Register 0 keeps only the latest. So three questions, one second apart, give you three measurements, however many updates go by.

If you ask a hundred times without a pause, that takes about 50 ms. Mostly no update falls into them, and you get one measurement a hundred times. Now and then one does, and you get two. You can't choose, because the chip doesn't know when you ask.

**On paper.** You ask without a pause for 400 ms. How many different measurements can you get? Draw the updates as above, and move your 400 ms along the line.

<details><summary>Answer</summary>Two or three. At least one update always falls into 400 ms, and sometimes two do. Three don't fit: from the first to the third it takes 500 ms.</details>

**It can't repair a wrong value.** One wild number moves the whole average. And an error of half a degree sits in every sample, so it sits in the average too.

The demo shows both.

## See it in C++

```cpp
// What an average can do, and what it cannot.
#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <thread>
#include <utility>
#include <vector>

#include "nk/bench.hpp"

using namespace std::chrono_literals;

struct Summary {
  double lowest, highest, average;
};

Summary take(nk::Sensor& sensor, int count, std::chrono::milliseconds pause) {
  double sum = 0, lowest = 0, highest = 0;
  for (int i = 0; i < count; ++i) {
    if (i > 0) std::this_thread::sleep_for(pause);
    const double value = sensor.read().value;
    if (i == 0 || value < lowest) lowest = value;
    if (i == 0 || value > highest) highest = value;
    sum += value;
  }
  return {lowest, highest, sum / count};
}

// Goes through a list, and takes the next value every 250 ms, like a chip that measures four
// times a second. You decide what the "room" does.
class ScriptedSensor : public nk::Sensor {
 public:
  explicit ScriptedSensor(std::vector<double> values) : values_(std::move(values)) {}
  nk::Reading read() override {
    const auto measurement = static_cast<std::size_t>((std::chrono::steady_clock::now() - start_) / 250ms);
    return {"temperature", values_.at(measurement % values_.size()), "C", nk::unix_ms_now()};
  }

 private:
  std::vector<double> values_;
  std::chrono::steady_clock::time_point start_ = std::chrono::steady_clock::now();
};

void report(const char* label, const Summary& s) {
  std::cout << std::left << std::setw(27) << label << std::right << std::fixed << std::setprecision(3)
            << "low " << s.lowest << "   high " << s.highest << "   average " << s.average << std::endl;
}

int main() {
  try {
    ScriptedSensor flicker({21.0, 21.0625, 21.0, 21.0625, 21.0625, 21.0, 21.0625, 21.0});
    report("flickers, 8 at once", take(flicker, 8, 0ms));
    ScriptedSensor again({21.0, 21.0625, 21.0, 21.0625, 21.0625, 21.0, 21.0625, 21.0});
    report("flickers, 8 in 2 seconds", take(again, 8, 250ms));
    ScriptedSensor one_bad({21.0, 21.0, 21.0, 21.0, 85.0, 21.0, 21.0, 21.0});
    report("one wild value, 8 in 2 s", take(one_bad, 8, 250ms));

    nk::Bench bench = nk::open_bench();
    std::cout << "\n" << (bench.simulated ? "a pretend" : "a real") << " bench, "
              << bench.temperature->read().metric << std::endl;
    report("8 in 2 seconds", take(*bench.temperature, 8, 250ms));
  } catch (const std::exception& problem) {
    std::cerr << "sample: " << problem.what() << "\n";
    return 1;
  }
}
```

- `take` works with any `Sensor&`. It keeps the lowest and the highest value beside the sum, because the average alone hides too much.
- `ScriptedSensor` plays a chip that measures four times a second. Time since `start_`, divided by 250 ms, is the number of the present measurement. Two questions between the same two updates get the same value. Two questions with an update in between don't.
- `values_.at(measurement % values_.size())` starts again at the front when the list is over.
- The last part takes 8 samples from your own bench.

## Run it

With `NK_SIM=1`. It takes about six seconds:

```text
pi@sentinel:~/course/code $ NK_SIM=1 ./build/m05/sample
flickers, 8 at once        low 21.000   high 21.000   average 21.000
flickers, 8 in 2 seconds   low 21.000   high 21.062   average 21.031
one wild value, 8 in 2 s   low 21.000   high 85.000   average 29.000

a pretend bench, temperature
8 in 2 seconds             low 21.209   high 22.486   average 21.882
```

- **The first two lines** are the same sensor with the same flicker. "8 at once" shows no spread at all, and that looks wonderfully steady. In truth no update fell between the eight questions, and it is a single measurement, seen eight times. The demo shows this on every run, because the clock of its scripted chip starts together with the questions. The clock of a real chip has been running for long, so now and then an update falls between eight quick questions too. Only the second line finds 21.031, a value between the steps, which a single reading can't show.
- **The third line** has seven good values and one 85. The average is 29.0, a number that nobody ever measured. Low and high give the game away, so print them while you are getting to know a sensor.
- **The last line** is the wave of the pretend bench. It moves with every reading, so its spread is large.

Now without `NK_SIM=1`. The first three lines stay the same, because they are scripted. The last one is your room. Expected on the Pi, if nobody touches the board: low and high are the same, or one or two steps of 0.0625 apart.

Without a TMP102 you see the processor's temperature. It is a much rougher sensor. This is a Pi 4B that had little to do:

```text
a real bench, cpu_temperature
8 in 2 seconds             low 29.693   high 31.641   average 30.545
```

Its steps are about half a degree, and it jumps by one or two degrees within these two seconds.

> **Common mistake:** Averaging to hide a problem. If one of your readings is 85 °C in a living room, don't ask how to smooth it. Ask where it comes from. A loose wire that is averaged away stays loose.

> **Pi 4B limit:** Waiting costs time, and nothing else. A program that sleeps for 250 ms between two samples uses practically no processor time. A loop that asks without a pause learns nothing more, and it has a price. The bus is busy nearly all the time, so everybody else has to wait for it, and the processor is woken about two thousand times a second. (It doesn't fill a core. During each transaction your program sleeps, as in lesson 6.)

> **On the bench:** Run `./build/m05/sample` with the TMP102, and then once more while you breathe on the sensor. Compare low and high. Then hold it beside an ordinary thermometer for ten minutes, away from the Pi, and note the difference. It tells you how far the two disagree. It doesn't tell you which one is right: two thermometers with the same error agree perfectly. To learn the accuracy you would need a third one that somebody has checked.

## Check yourself

1. A sensor has a resolution of 0.01 °C and an accuracy of ±3 °C. Is it useless?

<details><summary>Answer</summary>Not for changes. It can show that a room warms up by 0.2 °C, as long as its error stays the same meanwhile. It can't tell you whether you should wear a coat.</details>

2. You take the average of 100 samples within 50 ms. How much better is it than one sample of the TMP102?

<details><summary>Answer</summary>Hardly at all. The chip has a new value every 250 ms. So all 100 samples are the same measurement, or two different ones if an update falls into these 50 ms.</details>

3. Eight samples: low 21.0, high 21.0, average 21.0. Is the temperature exactly 21?

<details><summary>Answer</summary>No. It is the same step eight times. Perhaps it is even the same measurement. The truth may lie anywhere near that step, and the whole sensor may be off by half a degree or more.</details>

## Recap

- Resolution is the size of a step, and accuracy is the distance from the truth. Fine steps don't make a true number.
- Changes of one sensor are more trustworthy than its absolute values.
- An average makes a number steadier, and not true. It needs new measurements: leave 250 ms between two samples.

In the tutorial you build a thermometer from three LEDs. It shows how far the temperature has *moved*, and now you know why. In the lab you write what stands behind `read()`.
