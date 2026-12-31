// Collects everything that the other side says, until it has finished.
//   collect IP PORT [TEXT]     sends TEXT first, if there is one
#include <sys/socket.h>

#include <cerrno>
#include <cstring>
#include <exception>
#include <iostream>
#include <string>

#include "call.hpp"
#include "nk/bytes.hpp"

int main(int argc, char** argv) {
  if (argc != 3 && argc != 4) {
    std::cerr << "usage: collect IP PORT [TEXT]\n";
    return 2;
  }
  try {
    const nk::UniqueFd fd = call(argv[1], argv[2]);
    if (argc == 4) {
      const std::string question = argv[3] + std::string("\n");
      if (::send(fd.get(), question.data(), question.size(), 0) < 0) nk::throw_errno("send");
    }

    std::string all;
    nk::Bytes buffer(16);   // small on purpose: a message must not depend on it
    ssize_t received = 0;
    while ((received = ::recv(fd.get(), buffer.data(), buffer.size(), 0)) > 0) {
      all += nk::to_text(nk::ByteView(buffer).first(static_cast<std::size_t>(received)));
    }
    const int error = errno;   // means something only if received is -1
    if (received < 0) {
      std::cout << "cut off after " << all.size() << " bytes: " << std::strerror(error) << "\n";
      return 1;
    }
    std::cout << "the other side has finished, " << all.size() << " bytes:\n" << all;
    for (int again = 0; again < 3; ++again) {
      std::cout << "asked again: " << ::recv(fd.get(), buffer.data(), buffer.size(), 0) << "\n";
    }
  } catch (const std::exception& problem) {
    std::cerr << "collect: " << problem.what() << "\n";
    return 1;
  }
}
