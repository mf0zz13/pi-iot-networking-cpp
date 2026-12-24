// Asks one DNS question with your own nk/dns.hpp and prints the answer. This file is finished.
//   mydig NAME [A|AAAA|CNAME|TXT [SERVER [PORT]]]
// Without SERVER it asks the one that /etc/resolv.conf names.
#include <chrono>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <string>

#include "nk/dns.hpp"
#include "nk/ipv4.hpp"

using namespace std::chrono_literals;

std::optional<nk::DnsType> parse_type(const std::string& text) {
  if (text == "A") return nk::DnsType::A;
  if (text == "AAAA") return nk::DnsType::AAAA;
  if (text == "CNAME") return nk::DnsType::CNAME;
  if (text == "TXT") return nk::DnsType::TXT;
  return std::nullopt;
}

// The first IPv4 "nameserver" line of the system's own configuration.
std::string system_server() {
  std::ifstream file("/etc/resolv.conf");
  std::string line;
  while (std::getline(file, line)) {
    std::istringstream columns(line);
    std::string keyword, address;
    columns >> keyword >> address;
    if (keyword == "nameserver" && nk::Ipv4Addr::parse(address)) return address;
  }
  throw std::runtime_error("no IPv4 nameserver in /etc/resolv.conf");
}

// A TXT record can hold any bytes. Some of them would control the terminal, so do not print them.
std::string printable(std::string text) {
  for (char& c : text) {
    const auto byte = static_cast<unsigned char>(c);
    if (byte < 0x20 || byte > 0x7E) c = '?';
  }
  return text;
}

int main(int argc, char** argv) {
  const auto type = parse_type(argc > 2 ? argv[2] : "A");
  if (argc < 2 || argc > 5 || !type) {
    std::cerr << "usage: mydig NAME [A|AAAA|CNAME|TXT [SERVER [PORT]]]\n";
    return 2;
  }
  try {
    const std::string server = argc > 3 ? argv[3] : system_server();
    const int port = argc > 4 ? std::stoi(argv[4]) : 53;
    if (port < 1 || port > 65535) throw std::invalid_argument("the port must be 1 to 65535");

    // UDP loses datagrams, so ask up to three times.
    std::optional<nk::DnsResponse> response;
    for (int attempt = 0; attempt < 3 && !response; ++attempt) {
      response = nk::dns_lookup(server, argv[1], *type, 2s, static_cast<std::uint16_t>(port));
    }
    if (!response) {
      std::cerr << "no answer from " << server << "\n";
      return 1;
    }
    std::cout << "rcode " << response->rcode << ", " << response->answers.size() << " answers"
              << (response->truncated ? ", truncated" : "") << "\n";
    for (const nk::DnsRecord& record : response->answers) {
      std::cout << record.name << "  ttl " << record.ttl << "  type " << record.type << "  "
                << printable(record.value) << "\n";
    }
    return response->rcode == 0 ? 0 : 1;
  } catch (const std::exception& error) {
    std::cerr << "mydig: " << error.what() << "\n";
    return 1;
  }
}
