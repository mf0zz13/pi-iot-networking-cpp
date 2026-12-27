// Sequence numbers: how a receiver notices loss, repeats and overtaking.
// One datagram carries one number and nothing else: u32, big-endian.
//   numbered receive PORT                  reports; after the first number, 3 s of silence end it
//   numbered send ADDRESS PORT COUNT       sends COUNT numbered datagrams
#include <poll.h>
#include <sys/socket.h>

#include <chrono>
#include <cstdint>
#include <iostream>
#include <set>
#include <string>
#include <thread>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

class Counter {
 public:
  void received(std::uint32_t number) {
    std::cout << number;
    if (number > next_ + max_gap) {   // a stranger, or nonsense: do not fill our memory for it
      std::cout << " (ignored)";
    } else if (number >= next_) {
      for (; next_ < number; ++next_) missing_.insert(next_);   // a gap: perhaps only late
      next_ = number + 1;
    } else if (missing_.erase(number) == 1) {
      ++late_;
      std::cout << " (late)";
    } else {
      ++repeated_;
      std::cout << " (again)";
    }
    std::cout << std::endl;
  }

  void summary() const {
    std::cout << "highest number " << next_ - 1 << ", late " << late_ << ", repeated " << repeated_
              << ", missing " << missing_.size() << ":";
    for (const std::uint32_t number : missing_) std::cout << " " << number;
    std::cout << "\n";
  }

  bool started() const { return next_ > 0; }

 private:
  static constexpr std::uint32_t max_gap = 1000;
  std::uint32_t next_ = 0;            // the number we expect now
  std::set<std::uint32_t> missing_;   // skipped, and not seen since
  int late_ = 0;
  int repeated_ = 0;
};

nk::UniqueFd open_socket() {
  nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  return fd;
}

void receive(std::uint16_t port) {
  const nk::UniqueFd fd = open_socket();
  const nk::SocketAddress own = nk::resolve("127.0.0.1", port, SOCK_DGRAM).front();
  const std::string what = "bind " + own.to_string();   // before the call: it may change errno
  if (::bind(fd.get(), own.data(), own.length) < 0) nk::throw_errno(what);

  Counter counter;
  while (true) {
    pollfd waiter{fd.get(), POLLIN, 0};
    const int ready = ::poll(&waiter, 1, counter.started() ? 3000 : -1);
    if (ready < 0) nk::throw_errno("poll");
    if (ready == 0) break;
    std::uint8_t buffer[64];
    const ssize_t n = ::recvfrom(fd.get(), buffer, sizeof buffer, 0, nullptr, nullptr);
    if (n < 0) nk::throw_errno("recvfrom");
    if (n != 4) continue;   // not one of ours
    counter.received(nk::ByteReader(nk::ByteView(buffer, 4)).u32());
  }
  counter.summary();
}

void send(const std::string& address, std::uint16_t port, std::uint32_t count) {
  const nk::UniqueFd fd = open_socket();
  const nk::SocketAddress to = nk::resolve(address, port, SOCK_DGRAM).front();
  const std::string what = "send to " + to.to_string();
  for (std::uint32_t number = 0; number < count; ++number) {
    const nk::Bytes data = nk::ByteWriter().u32(number).take();
    if (::sendto(fd.get(), data.data(), data.size(), 0, to.data(), to.length) < 0) {
      nk::throw_errno(what);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  std::cout << "sent " << count << " datagrams\n";
}

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  try {
    if (mode == "receive" && argc == 3) {
      receive(static_cast<std::uint16_t>(std::stoi(argv[2])));
    } else if (mode == "send" && argc == 5) {
      send(argv[2], static_cast<std::uint16_t>(std::stoi(argv[3])),
           static_cast<std::uint32_t>(std::stoul(argv[4])));
    } else {
      std::cerr << "usage: numbered receive PORT | send ADDRESS PORT COUNT\n";
      return 2;
    }
  } catch (const std::exception& problem) {
    std::cerr << "numbered: " << problem.what() << "\n";
    return 1;
  }
}
