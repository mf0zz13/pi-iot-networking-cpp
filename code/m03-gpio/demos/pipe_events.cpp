// A pipe can play the part of a button: write a struct at one end, poll and read at the other.
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <iostream>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

struct Note {
  bool pressed;
  int number;
};

bool something_waits(int fd) {
  pollfd waiter{fd, POLLIN, 0};
  return poll(&waiter, 1, 0) > 0;  // timeout 0: look, but do not wait
}

int main() {
  int ends[2];
  if (pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("pipe2");
  const nk::UniqueFd reading(ends[0]);  // always the reading end first
  const nk::UniqueFd writing(ends[1]);

  std::cout << std::boolalpha << "anything there? " << something_waits(reading.get()) << "\n";
  for (int i = 1; i <= 2; ++i) {
    const Note note{i == 1, i};
    if (write(writing.get(), &note, sizeof note) < 0) nk::throw_errno("write");
  }
  std::cout << "anything there? " << something_waits(reading.get()) << "\n";

  while (something_waits(reading.get())) {
    Note note{};
    if (read(reading.get(), &note, sizeof note) != sizeof note) return 1;
    std::cout << "note " << note.number << ": " << (note.pressed ? "pressed" : "released") << "\n";
  }
  std::cout << "anything there? " << something_waits(reading.get()) << "\n";
  return 0;
}
