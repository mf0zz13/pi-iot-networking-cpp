// Calls a program, says one sentence, and hangs up.
//   hello_tcp IP PORT          for example: hello_tcp 127.0.0.1 9000
#include <sys/socket.h>

#include <exception>
#include <iostream>
#include <string>

#include "call.hpp"

void say_hello(const std::string& ip, const std::string& port) {
  const nk::UniqueFd fd = call(ip, port);
  std::cout << "connected, the socket is descriptor " << fd.get() << "\n";

  const std::string greeting = "hello from the Pi\n";
  const ssize_t sent = ::send(fd.get(), greeting.data(), greeting.size(), 0);
  if (sent < 0) nk::throw_errno("send");
  std::cout << "sent " << sent << " bytes\n";
}  // fd closes the socket here, and that ends the conversation

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: hello_tcp IP PORT\n";
    return 2;
  }
  try {
    say_hello(argv[1], argv[2]);
  } catch (const std::exception& problem) {
    std::cerr << "hello_tcp: " << problem.what() << "\n";
    return 1;
  }
}
