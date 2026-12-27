// Plays systemd for one program: starts it, listens to its messages, and kills it when it falls
// silent.   tiny_systemd SECONDS PROGRAM
#include <poll.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>

#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: tiny_systemd SECONDS PROGRAM\n";
    return 2;
  }
  const int limit_ms = std::atoi(argv[1]) * 1000;

  // A Unix socket: like UDP, but the address is a path and only this machine can reach it.
  const std::string path = "/tmp/tiny_systemd." + std::to_string(::getpid());
  sockaddr_un address{};
  address.sun_family = AF_UNIX;
  std::strncpy(address.sun_path, path.c_str(), sizeof address.sun_path - 1);
  const nk::UniqueFd socket(::socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!socket) nk::throw_errno("socket");
  if (::bind(socket.get(), reinterpret_cast<const sockaddr*>(&address), sizeof address) < 0)
    nk::throw_errno("bind " + path);

  const auto start = std::chrono::steady_clock::now();
  const auto say = [&](const std::string& text) {
    const std::chrono::duration<double> t = std::chrono::steady_clock::now() - start;
    std::cout << static_cast<int>(t.count() + 0.5) << " s  " << text << std::endl;
  };

  const pid_t child = ::fork();   // from here on there are two processes
  if (child < 0) {                // no child: kill(-1, ...) below would mean every process of ours
    std::perror("fork");
    ::unlink(path.c_str());
    return 1;
  }
  if (child == 0) {               // this one becomes PROGRAM
    ::setenv("NOTIFY_SOCKET", path.c_str(), 1);
    ::setenv("WATCHDOG_USEC", std::to_string(limit_ms * 1000L).c_str(), 1);
    ::execl(argv[2], argv[2], static_cast<char*>(nullptr));
    std::perror(argv[2]);
    ::_exit(127);
  }

  while (true) {
    pollfd waiting{socket.get(), POLLIN, 0};
    if (::poll(&waiting, 1, limit_ms) == 0) break;   // silent for too long
    char message[256];
    const ssize_t size = ::recv(socket.get(), message, sizeof message, 0);
    if (size > 0) say("got " + std::string(message, static_cast<std::size_t>(size)));
  }
  say("nothing for " + std::string(argv[1]) + " s: killing it");
  ::kill(child, SIGKILL);
  ::waitpid(child, nullptr, 0);
  ::unlink(path.c_str());
  return 0;
}
