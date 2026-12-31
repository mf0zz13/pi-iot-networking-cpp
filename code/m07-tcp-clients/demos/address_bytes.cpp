// Shows the form that connect() gets: the bytes of a sockaddr_in, right and wrong.
//   address_bytes IP PORT      for example: address_bytes 192.168.1.23 9000
#include <arpa/inet.h>
#include <netinet/in.h>

#include <cstdint>
#include <exception>
#include <iostream>
#include <string>

#include "call.hpp"   // for parse_number
#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"

void show(const std::string& title, const sockaddr_in& form) {
  const auto* first = reinterpret_cast<const std::uint8_t*>(&form);
  std::cout << title << "\n" << nk::hexdump(nk::ByteView(first, sizeof form));
  std::cout << "the kernel reads: port " << ntohs(form.sin_port) << " of "
            << nk::Ipv4Addr{ntohl(form.sin_addr.s_addr)}.to_string() << "\n\n";
}

int main(int argc, char** argv) {
  const auto ip = argc == 3 ? nk::Ipv4Addr::parse(argv[1]) : std::nullopt;
  if (!ip) {
    std::cerr << "usage: address_bytes IP PORT\n";
    return 2;
  }
  try {
    const auto port = static_cast<std::uint16_t>(parse_number(argv[2], 1, 65535));

    sockaddr_in form{};
    form.sin_family = AF_INET;
    form.sin_port = htons(port);
    form.sin_addr.s_addr = htonl(ip->value);
    show("with htons and htonl:", form);

    form.sin_port = port;               // the mistake: both conversions are left out
    form.sin_addr.s_addr = ip->value;
    show("without them:", form);
  } catch (const std::exception& problem) {
    std::cerr << "address_bytes: " << problem.what() << "\n";
    return 1;
  }
}
