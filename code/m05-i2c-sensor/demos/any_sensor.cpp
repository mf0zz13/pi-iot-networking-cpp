// One function, four sensors. It never learns where a number comes from.
#include <exception>
#include <iostream>

#include "nk/i2c.hpp"
#include "nk/sensor.hpp"

// Knows nothing about I2C, files or waves. It only knows that a sensor can be read.
void show(nk::Sensor& sensor) {
  const nk::Reading r = sensor.read();
  std::cout << r.metric << " = " << r.value << " " << r.unit << "   at " << r.unix_ms << "\n";
}

// A sensor of our own, for the day when you want to see minus 40 on your desk.
class FixedSensor : public nk::Sensor {
 public:
  explicit FixedSensor(double value) : value_(value) {}
  nk::Reading read() override { return {"temperature", value_, "C", nk::unix_ms_now()}; }

 private:
  double value_;
};

int main() {
  try {
    nk::FakeI2cBus bus;                            // a table in memory instead of two wires
    bus.set_register(0x48, 0x00, {0xF6, 0x00});    // the bytes that a cold sensor sends
    nk::Tmp102 cold(bus);
    show(cold);

    FixedSensor fixed(-40);
    show(fixed);

    nk::SimulatedSensor wave;
    for (int i = 0; i < 3; ++i) show(wave);

    nk::CpuTempSensor processor;                   // the text file from module 01
    show(processor);
  } catch (const std::exception& problem) {
    std::cerr << "any_sensor: " << problem.what() << "\n";
    return 1;
  }
}
