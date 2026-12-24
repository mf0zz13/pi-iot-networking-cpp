// What happens to a device that takes each receive for one command?
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

bool is_command(const std::string& text) {
  return text == "red on" || text == "green off" || text == "yellow on";
}

void send_three_and_receive(std::size_t buffer_size) {
  // Both ends of the conversation live in this one program.
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const std::uint16_t port = nk::local_port(listener.get());
  nk::UniqueFd sender = nk::tcp_connect("127.0.0.1", port);
  const nk::Accepted receiver = nk::tcp_accept(listener.get());

  for (const char* message : {"red on", "green off", "yellow on"}) {
    nk::send_all(sender.get(), nk::as_bytes(message));
  }
  sender.reset();   // close, so that the loop below ends
  std::this_thread::sleep_for(std::chrono::milliseconds(100));   // we are "busy"

  std::cout << "receive buffer of " << buffer_size << " bytes:\n";
  std::vector<std::uint8_t> buffer(buffer_size);
  int obeyed = 0;
  while (true) {
    const std::size_t n = nk::recv_some(receiver.fd.get(), buffer);
    if (n == 0) break;
    const std::string piece = nk::to_text(nk::ByteView(buffer).first(n));
    const bool known = is_command(piece);   // the mistake: a piece is not a message
    if (known) ++obeyed;
    std::cout << "  [" << piece << "] " << (known ? "obeyed" : "unknown command") << "\n";
  }
  std::cout << "  3 commands sent, " << obeyed << " obeyed\n";
}

int main() {
  send_three_and_receive(64);
  send_three_and_receive(10);
}
