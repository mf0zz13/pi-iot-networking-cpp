// The kernel on a bad day. You do not need to read this.
// A test program that includes this file has its own send(), recv(), socket(), close() and
// getaddrinfo(), and your header ends up calling them. They pass the work on to the real ones, but
// can first play tricks that real life plays rarely: accept only a part of the data, get
// interrupted by a signal, know no IPv6, or change errno although nothing went wrong.
#pragma once
#include <dlfcn.h>
#include <netdb.h>
#include <sys/socket.h>
#include <sys/syscall.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <initializer_list>
#include <string_view>

inline struct BadDay {
  std::size_t max_send = 0;           // not 0: one send() accepts at most this many bytes
  int interruptions = 0;              // this many send() or recv() calls fail with EINTR
  int bad_sockets = 0;                // this many socket() calls fail with EAFNOSUPPORT
  int lookup_errno = 0;               // not 0: getaddrinfo() fails with EAI_SYSTEM and this errno
  bool close_changes_errno = false;   // allowed: errno means something only after a failure
  // What your code asked for:
  int sends = 0;
  int family = -1;                    // of the last socket()
  addrinfo hints{};                   // of the last getaddrinfo()
} bad_day;

// Makes a bad day for one block. The closing brace ends it, also when an exception leaves the block.
class Today {
 public:
  explicit Today(const BadDay& plan) { bad_day = plan; }
  ~Today() { bad_day = {}; }
  Today(const Today&) = delete;
  Today& operator=(const Today&) = delete;
};

extern "C" ssize_t send(int fd, const void* data, std::size_t size, int flags) {
  ++bad_day.sends;
  if (bad_day.interruptions > 0) {
    --bad_day.interruptions;
    errno = EINTR;
    return -1;
  }
  if (bad_day.max_send > 0) size = std::min(size, bad_day.max_send);
  return ::syscall(SYS_sendto, fd, data, size, flags, nullptr, 0);
}

extern "C" ssize_t recv(int fd, void* data, std::size_t size, int flags) {
  if (bad_day.interruptions > 0) {
    --bad_day.interruptions;
    errno = EINTR;
    return -1;
  }
  return ::syscall(SYS_recvfrom, fd, data, size, flags, nullptr, nullptr);
}

extern "C" int socket(int family, int type, int protocol) noexcept {
  bad_day.family = family;
  if (bad_day.bad_sockets > 0) {
    --bad_day.bad_sockets;
    errno = EAFNOSUPPORT;
    return -1;
  }
  return static_cast<int>(::syscall(SYS_socket, family, type, protocol));
}

extern "C" int close(int fd) {
  const long result = ::syscall(SYS_close, fd);
  if (result == 0 && bad_day.close_changes_errno) errno = 0;
  return static_cast<int>(result);
}

// Two invented names. "two-doors" is 127.0.0.2 and then 127.0.0.1; both are this machine.
// "three-doors" is 127.0.0.2, then 2001:db8::7, then 127.0.0.1.
extern "C" int getaddrinfo(const char* name, const char* service, const addrinfo* hints, addrinfo** list) {
  static const auto real = reinterpret_cast<decltype(&getaddrinfo)>(::dlsym(RTLD_NEXT, "getaddrinfo"));
  bad_day.hints = hints == nullptr ? addrinfo{} : *hints;
  if (bad_day.lookup_errno != 0) {
    errno = bad_day.lookup_errno;
    return EAI_SYSTEM;
  }
  const std::string_view wanted = name == nullptr ? "" : name;
  if (wanted != "two-doors" && wanted != "three-doors") return real(name, service, hints, list);
  addrinfo any_family = bad_day.hints;
  any_family.ai_family = AF_UNSPEC;
  addrinfo** end = list;
  for (const char* address : {"127.0.0.2", "2001:db8::7", "127.0.0.1"}) {
    if (wanted == "two-doors" && std::string_view(address) == "2001:db8::7") continue;
    if (const int code = real(address, service, &any_family, end); code != 0) return code;
    while (*end != nullptr) end = &(*end)->ai_next;
  }
  return 0;
}
