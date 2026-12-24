// Two threads need the same two mutexes and take them in a different order. Both wait for ever.
//   deadlock          hangs: stop it with Ctrl-C
//   deadlock turns    one thread after the other: works, but the mistake is still there
//   deadlock fixed    takes both mutexes in one step
#include <chrono>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>

using namespace std::chrono_literals;

std::mutex sensor_mutex;
std::mutex leds_mutex;

void show_temperature() {
  std::lock_guard sensor(sensor_mutex);
  std::this_thread::sleep_for(100ms);     // reading the sensor takes a moment
  std::lock_guard leds(leds_mutex);       // then the result goes to the LEDs
  std::cout << "temperature shown\n";
}

void show_error() {
  std::lock_guard leds(leds_mutex);
  std::this_thread::sleep_for(100ms);     // switching the LEDs
  std::lock_guard sensor(sensor_mutex);   // then have a look at the sensor
  std::cout << "error shown\n";
}

void show_temperature_fixed() {
  std::scoped_lock both(sensor_mutex, leds_mutex);
  std::this_thread::sleep_for(100ms);
  std::cout << "temperature shown\n";
}

void show_error_fixed() {
  std::scoped_lock both(leds_mutex, sensor_mutex);   // here the order does not matter
  std::this_thread::sleep_for(100ms);
  std::cout << "error shown\n";
}

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  const bool fixed = mode == "fixed";
  {
    std::jthread first(fixed ? show_temperature_fixed : show_temperature);
    if (mode == "turns") first.join();   // wait here, so that the two never meet
    std::jthread second(fixed ? show_error_fixed : show_error);
  }
  std::cout << "both finished\n";
}
