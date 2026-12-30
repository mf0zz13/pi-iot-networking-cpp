// Opens a door, and never lets anybody in. The kernel lets them queue all the same.
//   full_house PORT BACKLOG    for example: full_house 5050 1
#include <exception>
#include <iostream>

#include "door.hpp"

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: full_house PORT BACKLOG\n";
    return 2;
  }
  try {
    const nk::UniqueFd door = open_door("127.0.0.1", argv[1], parse_number(argv[2], 0, 4096));
    std::cout << "the door is open, and nobody is at the desk  (press Enter)" << std::flush;
    std::cin.get();
  } catch (const std::exception& problem) {
    std::cerr << "full_house: " << problem.what() << "\n";
    return 1;
  }
}
