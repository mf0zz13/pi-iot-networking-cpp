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
