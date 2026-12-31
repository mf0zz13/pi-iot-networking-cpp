// Sends 8 MiB, and shows how much each send() really accepted.
//   big_send IP PORT
#include <sys/socket.h>
#include <sys/time.h>

#include <cerrno>
#include <exception>
#include <iostream>

#include "call.hpp"
#include "nk/bytes.hpp"

void send_and_show(int fd, nk::ByteView rest) {
  for (int number = 1; !rest.empty(); ++number) {
    const ssize_t sent = ::send(fd, rest.data(), rest.size(), MSG_NOSIGNAL);
    const int error = errno;
    std::cout << "send #" << number << ": offered " << rest.size() << ", ";
    if (sent >= 0) {
      std::cout << "accepted " << sent << std::endl;
      rest = rest.subspan(static_cast<std::size_t>(sent));   // step over what was accepted
    } else if (error == EAGAIN) {
      std::cout << "no room for 2 seconds, trying again" << std::endl;
    } else if (error == EINTR) {
      std::cout << "interrupted, trying again" << std::endl;   // lesson 9: nothing was accepted
    } else {
      errno = error;
      nk::throw_errno("send");
    }
  }
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: big_send IP PORT\n";
    return 2;
  }
  try {
    const nk::UniqueFd fd = call(argv[1], argv[2]);
    const timeval two_seconds{2, 0};   // lesson 8, for the other direction
    if (::setsockopt(fd.get(), SOL_SOCKET, SO_SNDTIMEO, &two_seconds, sizeof two_seconds) != 0) {
      nk::throw_errno("SO_SNDTIMEO");
    }
    const nk::Bytes data(8 * 1024 * 1024, 'x');
    send_and_show(fd.get(), data);
    std::cout << "the kernel has accepted all " << data.size() << " bytes\n";
  } catch (const std::exception& problem) {
    std::cerr << "big_send: " << problem.what() << "\n";
    return 1;
  }
}
