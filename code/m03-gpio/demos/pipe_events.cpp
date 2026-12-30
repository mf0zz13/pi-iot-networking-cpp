// A pipe can play the part of a button: write a struct at one end, poll and read at the other.
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <cstdint>
#include <iostream>
#include <stdexcept>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

struct Note {  // two numbers of 4 bytes, and no unused byte between them
  std::int32_t number;
  std::int32_t pressed;  // 1: pressed, 0: released
};

bool something_waits(int fd) {
  pollfd waiter{fd, POLLIN, 0};
  if (poll(&waiter, 1, 0) < 0) nk::throw_errno("poll");  // timeout 0: look, but do not wait
  return (waiter.revents & POLLIN) != 0;
}

int main() {
  try {
    int ends[2];
    if (pipe2(ends, O_CLOEXEC) < 0) nk::throw_errno("pipe2");
    const nk::UniqueFd reading(ends[0]);  // always the reading end first
    const nk::UniqueFd writing(ends[1]);

    std::cout << std::boolalpha << "anything there? " << something_waits(reading.get()) << "\n";
    for (const Note note : {Note{1, 1}, Note{2, 0}}) {
      if (write(writing.get(), &note, sizeof note) < 0) nk::throw_errno("write");
    }
    std::cout << "anything there? " << something_waits(reading.get()) << "\n";

    while (something_waits(reading.get())) {
      Note note{};
      const ssize_t got = read(reading.get(), &note, sizeof note);
      if (got < 0) nk::throw_errno("read");
      if (got != sizeof note) throw std::runtime_error("read: not a whole note");
      std::cout << "note " << note.number << ": " << (note.pressed == 1 ? "pressed" : "released") << "\n";
    }
    std::cout << "anything there? " << something_waits(reading.get()) << "\n";
  } catch (const std::exception& e) {
    std::cerr << "pipe_events: " << e.what() << "\n";
    return 1;
  }
  return 0;
}
