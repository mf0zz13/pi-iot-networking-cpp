// A device that takes each receive for one command. When does that work, and when not?
#include <exception>
#include <iostream>
#include <string>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

struct Scene {
  std::string title;
  std::vector<std::string> parts;   // one send_all for each
  bool looks_after_each_send;       // false: the device is busy until everything is sent
  std::size_t room;                 // the size of its receive buffer
};

bool is_command(const std::string& text) {
  return text == "red on" || text == "green off" || text == "yellow on";
}

void play(const Scene& scene) {
  // Both ends of the conversation live in this one program.
  const nk::UniqueFd listener = nk::tcp_listen(0);
  nk::UniqueFd sender = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
  const nk::Accepted device = nk::tcp_accept(listener.get());

  nk::Bytes buffer(scene.room);
  int obeyed = 0;
  const auto receive_once = [&] {
    const std::size_t count = nk::recv_some(device.fd.get(), buffer);
    if (count == 0) return false;
    const std::string piece = nk::to_text(nk::ByteView(buffer).first(count));
    if (is_command(piece)) ++obeyed;   // the mistake: a piece is not a message
    std::cout << " [" << piece << "]";
    return true;
  };

  std::cout << scene.title << "\n ";
  for (const std::string& part : scene.parts) {
    nk::send_all(sender.get(), nk::as_bytes(part));
    if (scene.looks_after_each_send) receive_once();
  }
  sender.reset();   // hang up, so that the next loop ends
  while (receive_once()) {
  }
  std::cout << "\n  obeyed: " << obeyed << " of 3\n";
}

int main() {
  try {
    const std::vector<std::string> commands{"red on", "green off", "yellow on"};
    play({"1. the device looks after every send", commands, true, 64});
    play({"2. it is busy, and looks later", commands, false, 64});
    play({"3. busy, and room for only 10 bytes", commands, false, 10});
    play({"4. never busy, but one command comes in two parts",
          {"red", " on", "green off", "yellow on"}, true, 64});
  } catch (const std::exception& problem) {
    std::cerr << "glued_messages: " << problem.what() << "\n";
    return 1;
  }
}
