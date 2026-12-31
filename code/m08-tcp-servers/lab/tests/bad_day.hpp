// The kernel on a bad day. You do not need to read this.
// A test program that includes this file has its own socket(), setsockopt(), listen(), accept4() and
// getnameinfo(), and your header ends up calling them. They pass the work on to the real ones, but
// can first play tricks that real life plays rarely: a visitor who gives up in the queue, a signal,
// no descriptor left, or an errno that changes although nothing went wrong.
#pragma once
#include <dlfcn.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <cerrno>
#include <vector>

struct BadDay {
  int socket_errno = 0;               // not 0: socket() fails with this errno
  int reuse_errno = 0;                // not 0: setsockopt(SO_REUSEADDR) fails with this errno
  int listen_errno = 0;               // not 0: listen() fails with this errno
  std::vector<int> accept_errnos{};   // the next accept4() calls fail with these, one after the other
  bool names_change_errno = false;    // allowed: errno means something only after a failure
  // What your code asked for:
  int family = -1;                    // of the last socket()
  int backlog = -1;                   // of the last listen()
  int accepts = 0;
};
inline BadDay bad_day;

// Makes a bad day for one block. The closing brace ends it, also when an exception leaves the block.
class Today {
 public:
  explicit Today(const BadDay& plan) { bad_day = plan; }
  ~Today() { bad_day = {}; }
  Today(const Today&) = delete;
  Today& operator=(const Today&) = delete;
};

extern "C" int socket(int family, int type, int protocol) noexcept {
  bad_day.family = family;
  if (bad_day.socket_errno != 0) {
    errno = bad_day.socket_errno;
    return -1;
  }
  return static_cast<int>(::syscall(SYS_socket, family, type, protocol));
}

extern "C" int setsockopt(int fd, int level, int option, const void* value, socklen_t size) noexcept {
  if (bad_day.reuse_errno != 0 && level == SOL_SOCKET && option == SO_REUSEADDR) {
    errno = bad_day.reuse_errno;
    return -1;
  }
  return static_cast<int>(::syscall(SYS_setsockopt, fd, level, option, value, size));
}

extern "C" int listen(int fd, int backlog) noexcept {
  bad_day.backlog = backlog;
  if (bad_day.listen_errno != 0) {
    errno = bad_day.listen_errno;
    return -1;
  }
  return static_cast<int>(::syscall(SYS_listen, fd, backlog));
}

extern "C" int accept4(int fd, sockaddr* address, socklen_t* length, int flags) {
  ++bad_day.accepts;
  if (!bad_day.accept_errnos.empty()) {
    errno = bad_day.accept_errnos.front();
    bad_day.accept_errnos.erase(bad_day.accept_errnos.begin());
    // Stricter than Linux, which leaves the length alone after a failure. With a 0 in it, a program
    // that does not set the length before every attempt can be told from one that does.
    if (length != nullptr) *length = 0;
    return -1;
  }
  return static_cast<int>(::syscall(SYS_accept4, fd, address, length, flags));
}

extern "C" int getnameinfo(const sockaddr* address, socklen_t length, char* host, socklen_t host_size,
                           char* service, socklen_t service_size, int flags) {
  static const auto real = reinterpret_cast<decltype(&getnameinfo)>(::dlsym(RTLD_NEXT, "getnameinfo"));
  const int code = real(address, length, host, host_size, service, service_size, flags);
  if (bad_day.names_change_errno) errno = ENOTTY;
  return code;
}
