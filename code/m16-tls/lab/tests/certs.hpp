// Helpers for the tests: fresh certificates, and two connected sockets on this machine.
#pragma once
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

#include <chrono>
#include <csignal>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <utility>

#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nk/unique_fd.hpp"
#include "nktest.hpp"

namespace testcerts {

// A directory with new certificates. The keys are made when the test starts and are deleted when
// it ends, so no private key is ever stored in the course.
class Certs {
 public:
  Certs() {
    std::string name = (std::filesystem::temp_directory_path() / "m16-certs-XXXXXX").string();
    if (!::mkdtemp(name.data())) nk::throw_errno("mkdtemp");
    dir_ = name;
    const auto here = std::filesystem::absolute(__FILE__).parent_path();
    const auto script = (here / "../../../tools/make_test_certs.sh").lexically_normal().string();
    const pid_t pid = ::fork();
    if (pid < 0) nk::throw_errno("fork");
    if (pid == 0) {
      ::close(STDOUT_FILENO);   // it has nothing to say unless something fails
      ::open("/dev/null", O_WRONLY);
      ::execlp("bash", "bash", script.c_str(), dir_.c_str(), nullptr);
      ::_exit(127);
    }
    int status = 0;
    ::waitpid(pid, &status, 0);
    if (status != 0) throw nktest::Failure{"tools/make_test_certs.sh failed. Is openssl installed?"};
  }
  ~Certs() {
    std::error_code ignored;
    std::filesystem::remove_all(dir_, ignored);
  }
  Certs(const Certs&) = delete;
  Certs& operator=(const Certs&) = delete;

  const std::string& dir() const { return dir_; }

 private:
  std::string dir_;
};

inline const std::string& cert_dir() {
  static const Certs certs;
  return certs.dir();
}
inline std::string cert(const std::string& file) { return cert_dir() + "/" + file; }

// Two ends of one TCP connection. The time limit keeps a wrong answer from hanging the test.
struct Sockets {
  nk::UniqueFd client, server;
  Sockets() {
    const auto listener = nk::tcp_listen(0);
    client = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
    server = nk::tcp_accept(listener.get()).fd;
    nk::set_io_timeout(client.get(), std::chrono::seconds(3));
    nk::set_io_timeout(server.get(), std::chrono::seconds(3));
  }
};

inline void check(bool good, const std::string& message) {
  if (!good) throw nktest::Failure{message};
}

}  // namespace testcerts
