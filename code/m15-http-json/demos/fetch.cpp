// Fetches a page, with three ideas of where the answer ends.
//   fetch URL close     ask the server to close, and read until it does
//   fetch URL wait      do not ask, and still read until it closes
//   fetch URL length    count the body, and use the same connection twice
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>
#include <system_error>

#include "nk/bytes.hpp"
#include "nk/connect.hpp"
#include "nk/tcp.hpp"

using namespace std::chrono_literals;

struct Place {
  std::string host;
  std::uint16_t port = 80;
  std::string path = "/";
};

// http://host:port/path, cut from left to right.
Place split_url(std::string url) {
  const std::string scheme = "http://";
  if (!url.starts_with(scheme)) throw std::invalid_argument("the URL must start with http://");
  url.erase(0, scheme.size());

  Place place;
  const std::size_t slash = url.find('/');
  if (slash != std::string::npos) {
    place.path = url.substr(slash);
    url.erase(slash);
  }
  const std::size_t colon = url.find(':');
  if (colon != std::string::npos) {
    const char* const end = url.data() + url.size();
    const auto result = std::from_chars(url.data() + colon + 1, end, place.port);
    if (result.ec != std::errc{} || result.ptr != end) throw std::invalid_argument("bad port");
    url.erase(colon);
  }
  if (url.empty()) throw std::invalid_argument("the URL has no host");
  place.host = url;
  return place;
}

// Adds what arrives next to `text`. False: the server closed the connection.
bool receive_more(int fd, std::string& text) {
  std::array<std::uint8_t, 1024> buffer;
  const std::size_t count = nk::recv_some(fd, buffer);
  text += nk::to_text(nk::ByteView(buffer).first(count));
  return count > 0;
}

// Reads one answer and leaves the connection open. Crude: it expects the header in exactly this
// spelling, and std::stoul is too trusting. Lesson 4 looks at that.
std::string receive_counted(int fd) {
  std::string text;
  std::size_t head = 0;
  while ((head = text.find("\r\n\r\n")) == std::string::npos) {
    if (!receive_more(fd, text)) throw std::runtime_error("closed inside the headers");
  }
  const std::string name = "\r\nContent-Length: ";
  const std::size_t at = text.find(name);
  if (at == std::string::npos || at > head) throw std::runtime_error("no Content-Length");
  const std::size_t whole = head + 4 + std::stoul(text.substr(at + name.size()));
  while (text.size() < whole) {
    if (!receive_more(fd, text)) throw std::runtime_error("closed inside the body");
  }
  return text;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: fetch URL close|wait|length\n";
    return 2;
  }
  const std::string mode = argv[2];
  const auto start = std::chrono::steady_clock::now();
  const auto elapsed = [&start] {
    const auto time = std::chrono::steady_clock::now() - start;
    return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(time).count()) + " ms";
  };
  try {
    const Place place = split_url(argv[1]);
    std::cout << "host " << place.host << ", port " << place.port << ", path " << place.path << "\n";
    const nk::UniqueFd fd = nk::tcp_connect_timeout(place.host, place.port, 3s);
    nk::set_io_timeout(fd.get(), 3s);

    std::string request = "GET " + place.path + " HTTP/1.1\r\nHost: " + place.host + "\r\n";
    if (mode == "close") request += "Connection: close\r\n";
    request += "\r\n";

    if (mode == "length") {
      for (int round = 1; round <= 2; ++round) {
        nk::send_all(fd.get(), nk::as_bytes(request));
        const std::string answer = receive_counted(fd.get());
        std::cout << "answer " << round << ": " << answer.size() << " bytes after " << elapsed() << "\n";
      }
      return 0;
    }

    nk::send_all(fd.get(), nk::as_bytes(request));
    std::string answer;
    try {
      while (receive_more(fd.get(), answer)) {}
      std::cout << answer << "[server closed after " << elapsed() << "]\n";
    } catch (const std::system_error& problem) {
      std::cout << answer << "[gave up after " << elapsed() << ": " << problem.what() << "]\n";
    }
  } catch (const std::exception& problem) {
    std::cerr << "fetch: " << problem.what() << "\n";
    return 1;
  }
}
