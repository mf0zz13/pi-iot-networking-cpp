// Two jobs at once: one thread blinks the yellow LED while another waits for the keyboard.
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include "nk/bench.hpp"

using namespace std::chrono_literals;

void blink(nk::OutputPin& led, int times) {
  for (int i = 0; i < times; ++i) {
    led.set(true);
    std::this_thread::sleep_for(300ms);
    led.set(false);
    std::this_thread::sleep_for(300ms);
  }
}

int main() {
  nk::Bench bench = nk::open_bench();
  std::jthread blinker([&bench] { blink(*bench.yellow, 8); });

  std::cout << "What is your name? " << std::flush;
  std::string name;
  std::getline(std::cin, name);   // this thread waits here, and the LED keeps blinking
  std::cout << "Hello " << name << ". Waiting for the blinker to finish." << std::endl;
}   // destroyed in reverse order: first blinker (waits for its thread), then bench
