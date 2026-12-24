// A web server that knows one answer. It shows every request exactly as it arrived.
//   one_page [bind-address]          always port 8080, default 127.0.0.1
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

using namespace std::chrono_literals;

// Makes the invisible line endings visible.
void show(const std::string& text) {
  for (const char c : text) {
    if (c == '\r') std::cout << "\\r";
    else if (c == '\n') std::cout << "\\n\n";
    else std::cout << c;
  }
  std::cout << "---- " << text.size() << " bytes" << std::endl;
}

void serve(int fd) {
  nk::set_io_timeout(fd, 60s);   // time enough to type by hand
  std::string received;
  std::array<std::uint8_t, 1024> buffer;
  while (true) {
    const std::size_t count = nk::recv_some(fd, buffer);
    if (count == 0) return;
    received += nk::to_text(nk::ByteView(buffer).first(count));

    // An empty line ends the request: the end of one line, directly followed by another end.
    const std::size_t end = received.find("\r\n\r\n");
    if (end == std::string::npos) continue;
    const std::string request = received.substr(0, end + 4);
    received.erase(0, end + 4);
    show(request);

    const std::string body = "Hello from the Pi\n";
    nk::send_all(fd, nk::as_bytes("HTTP/1.1 200 OK\r\n"
                                  "Content-Type: text/plain\r\n"
                                  "Content-Length: " + std::to_string(body.size()) + "\r\n"
                                  "\r\n" + body));
    if (request.find("\r\nConnection: close\r\n") != std::string::npos) return;
  }
}

int main(int argc, char** argv) {
  try {
    const nk::UniqueFd listener = nk::tcp_listen(8080, argc > 1 ? argv[1] : "127.0.0.1");
    std::cout << "one_page is waiting on port 8080" << std::endl;
    while (true) {
      const nk::Accepted visitor = nk::tcp_accept(listener.get());
      try {
        serve(visitor.fd.get());
      } catch (const std::system_error& problem) {
        std::cout << "visitor dropped: " << problem.what() << std::endl;
      }
    }
  } catch (const std::exception& problem) {
    std::cerr << "one_page: " << problem.what() << "\n";
    return 1;
  }
}
