// Prints one line for every frame on an interface of this Pi.
//   lab_sniff eth0          everything except your own SSH session
//   lab_sniff eth0 ICMP     only lines that contain this text
// Needs CAP_NET_RAW: sudo setcap cap_net_raw+ep ./lab_sniff
// For your own machine, on your own network.
#include <sys/socket.h>

#include <cerrno>
#include <iostream>
#include <string>

#include "nk/packet.hpp"
#include "nk/raw_socket.hpp"

// Over SSH, each line we print leaves in a frame of port 22. Printing a line about that frame
// would cause the next one, and so on for ever.
bool is_ssh(const std::string& line) {
  return line.starts_with("TCP ") && line.find(":22 ") != std::string::npos;
}

int main(int argc, char** argv) {
  if (argc < 2 || argc > 3) {
    std::cerr << "usage: lab_sniff INTERFACE [TEXT]\n";
    return 2;
  }
  const std::string wanted = argc > 2 ? argv[2] : "";
  try {
    const nk::UniqueFd tap = nk::packet_socket(argv[1]);
    nk::Bytes buffer(65536);
    while (true) {
      const ssize_t size = ::recv(tap.get(), buffer.data(), buffer.size(), 0);
      if (size < 0) {
        if (errno == EINTR) continue;
        nk::throw_errno("receive frame");
      }
      std::string line;
      try {
        line = nk::describe_frame(nk::ByteView(buffer).first(static_cast<std::size_t>(size)));
      } catch (const nk::ParseError& problem) {
        line = std::string("damaged frame: ") + problem.what();
      }
      if (is_ssh(line) || line.find(wanted) == std::string::npos) continue;
      std::cout << line << std::endl;
    }
  } catch (const std::system_error& problem) {
    std::cerr << "lab_sniff: " << problem.what() << "\n";
    return 1;
  }
}
