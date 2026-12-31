// Sends one line per second. End the other side, and see what a send to nobody does.
//   gone IP PORT signal|error
#include <sys/socket.h>

#include <chrono>
#include <exception>
#include <iostream>
#include <string>
#include <thread>

#include "call.hpp"

int main(int argc, char** argv) {
  const std::string mode = argc == 4 ? argv[3] : "";
  if (mode != "signal" && mode != "error") {
    std::cerr << "usage: gone IP PORT signal|error\n";
    return 2;
  }
  const int flags = mode == "error" ? MSG_NOSIGNAL : 0;
  try {
    const nk::UniqueFd fd = call(argv[1], argv[2]);
    for (int i = 1; i <= 30; ++i) {
      const std::string line = "line " + std::to_string(i) + "\n";
      if (::send(fd.get(), line.data(), line.size(), flags) < 0) nk::throw_errno("send");
      std::cout << "sent line " << i << std::endl;
      std::this_thread::sleep_for(std::chrono::seconds(1));
    }
  } catch (const std::exception& problem) {
    std::cout << problem.what() << "\n";
    std::cout << "still alive: we can clean up, and call again later\n";
    return 1;
  }
}
