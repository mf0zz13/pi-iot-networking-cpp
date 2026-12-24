// Asks the kernel for copies of whole frames and shows the first 14 bytes of each one.
// Needs CAP_NET_RAW. For your own machine, on your own network.
#include <arpa/inet.h>
#include <linux/if_ether.h>
#include <linux/if_packet.h>
#include <net/if.h>
#include <sys/socket.h>

#include <charconv>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

nk::UniqueFd open_tap(const std::string& interface) {
  const unsigned index = ::if_nametoindex(interface.c_str());
  if (index == 0) nk::throw_errno("interface '" + interface + "'");

  nk::UniqueFd fd(::socket(AF_PACKET, SOCK_RAW | SOCK_CLOEXEC, 0));   // 0: deliver nothing yet
  if (!fd) nk::throw_errno("packet socket");

  sockaddr_ll where{};   // the "address" of a packet socket: which interface, which kind of frame
  where.sll_family = AF_PACKET;
  where.sll_protocol = htons(ETH_P_ALL);   // every kind
  where.sll_ifindex = static_cast<int>(index);
  if (::bind(fd.get(), reinterpret_cast<const sockaddr*>(&where), sizeof where) < 0) {
    nk::throw_errno("bind to " + interface);
  }
  return fd;
}

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: frame_tap INTERFACE [FRAMES]\n";
    return 2;
  }
  std::size_t wanted = 4;
  if (argc > 2) {
    const std::string_view text = argv[2];
    std::from_chars(text.data(), text.data() + text.size(), wanted);
  }

  try {
    const nk::UniqueFd tap = open_tap(argv[1]);
    nk::Bytes buffer(65536);
    std::vector<nk::Bytes> frames;
    while (frames.size() < wanted) {
      const ssize_t size = ::recv(tap.get(), buffer.data(), buffer.size(), 0);   // one frame per call
      if (size < 0) nk::throw_errno("recv");
      frames.emplace_back(buffer.begin(), buffer.begin() + size);
    }
    // Printed only now. Over SSH, every line we print travels in a frame, and we would record that too.
    for (const nk::Bytes& frame : frames) {
      std::cout << frame.size() << " bytes\n" << nk::hexdump(nk::ByteView(frame).first(14));
    }
  } catch (const std::exception& problem) {
    std::cerr << "frame_tap: " << problem.what() << "\n";
    return 1;
  }
}
