// A name server for the tests. It runs in a second process on this machine, so the tests can
// decide exactly what your client gets to see. Nothing here ever uses the internet.
#pragma once
#include <signal.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <functional>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp_server.hpp"   // local_port()
#include "nk/udp.hpp"
#include "nk/unique_fd.hpp"

class FakeDns {
 public:
  // Called for every question. `server` is the socket the client asked, `stranger` another one.
  using Script = std::function<void(int server, int stranger, const nk::Datagram& question)>;

  explicit FakeDns(const Script& script) {
    // Both sockets exist before the split, so a question can never arrive too early.
    const nk::UniqueFd server = nk::udp_bind(0);
    const nk::UniqueFd stranger = nk::udp_bind(0);
    port_ = nk::local_port(server.get());
    pid_ = ::fork();   // from here on there are two processes
    if (pid_ < 0) nk::throw_errno("fork");
    if (pid_ == 0) {
      ::prctl(PR_SET_PDEATHSIG, SIGKILL);   // a crashed test must not leave servers behind
      try {
        while (const auto question = nk::udp_receive(server.get(), std::chrono::seconds(20))) {
          script(server.get(), stranger.get(), *question);
        }
      } catch (...) {
      }
      ::_exit(0);
    }
  }
  ~FakeDns() {
    ::kill(pid_, SIGKILL);
    ::waitpid(pid_, nullptr, 0);
  }
  FakeDns(const FakeDns&) = delete;
  FakeDns& operator=(const FakeDns&) = delete;

  std::uint16_t port() const { return port_; }

 private:
  pid_t pid_ = -1;
  std::uint16_t port_ = 0;
};

// The question again, as an answer with one A record.
inline nk::Bytes answer_for(nk::ByteView question, std::uint32_t address) {
  nk::ByteWriter out;
  out.bytes(question.first(2)).u16(0x8180).u16(1).u16(1).u16(0).u16(0).bytes(question.subspan(12));
  out.u16(0xC00C).u16(1).u16(1).u32(60).u16(4).u32(address);
  return out.take();
}
