// Five ways in which a connection can fail, seen from the client's side. All on this Pi.
#include <sys/socket.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <system_error>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

enum class Fault { Refuse, Reset, PoliteEnd, Silence, Damage };

// The server's side of the accident.
void break_it(Fault fault, nk::UniqueFd& connection) {
  if (fault == Fault::Reset) {
    const linger at_once{1, 0};   // on close: do not wait, do not say goodbye, send RST
    ::setsockopt(connection.get(), SOL_SOCKET, SO_LINGER, &at_once, sizeof at_once);
    connection.reset();
  } else if (fault == Fault::PoliteEnd) {
    connection.reset();
  } else if (fault == Fault::Damage) {
    std::string answer = R"({"value":21.5})";
    answer[9] ^= 0x01;            // one bit
    nk::send_all(connection.get(), nk::as_bytes(answer));
  }                               // Silence: we do nothing, and that is the fault
}

// What the client notices: a sentence.
std::string look(Fault fault) {
  try {
    nk::UniqueFd door = nk::tcp_listen(0);
    const std::uint16_t port = nk::local_port(door.get());
    if (fault == Fault::Refuse) door.reset();
    const nk::UniqueFd client = nk::tcp_connect("127.0.0.1", port);
    nk::set_io_timeout(client.get(), 1500ms);
    nk::UniqueFd server = nk::tcp_accept(door.get()).fd;
    break_it(fault, server);
    std::array<std::uint8_t, 100> buffer;
    const std::size_t count = nk::recv_some(client.get(), buffer);
    if (count == 0) return "recv returned 0";
    return "received " + nk::to_text(nk::ByteView(buffer).first(count));
  } catch (const std::system_error& problem) {
    return problem.code().message();
  }
}

int main() {
  const std::pair<const char*, Fault> cases[] = {{"refuse", Fault::Refuse},
                                                 {"reset", Fault::Reset},
                                                 {"polite end", Fault::PoliteEnd},
                                                 {"silence", Fault::Silence},
                                                 {"damage", Fault::Damage}};
  for (const auto& [name, fault] : cases) {
    const auto start = Clock::now();
    const std::string seen = look(fault);
    const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start);
    std::cout << std::left << std::setw(11) << name << std::right << std::setw(5) << took.count()
              << " ms   " << seen << "\n";
  }
}
