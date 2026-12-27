// A bad network in a box. Stands between two UDP programs and drops, doubles and delays.
//   lossy_relay PORT TARGET-ADDRESS TARGET-PORT DROP DOUBLE HOLD [SEED]
// DROP, DOUBLE and HOLD are the chances for each datagram, in percent. "Hold" keeps a datagram
// back until another one has overtaken it, or until nothing has arrived for 300 ms. The same
// SEED gives the same decisions in the same order; the first datagram to arrive gets the first one.
#include <poll.h>
#include <sys/socket.h>

#include <cstdint>
#include <iostream>
#include <optional>
#include <random>
#include <string>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

struct Parcel {
  nk::Bytes data;
  nk::SocketAddress to;
};

class Relay {
 public:
  Relay(std::uint16_t port, nk::SocketAddress target, unsigned drop, unsigned twice, unsigned hold,
        std::uint32_t seed)
      : fd_(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0)), target_(target),
        drop_(drop), twice_(twice), hold_(hold), dice_(seed) {
    if (!fd_) nk::throw_errno("socket");
    const nk::SocketAddress own = nk::resolve("127.0.0.1", port, SOCK_DGRAM).front();
    const std::string what = "bind " + own.to_string();   // before the call: it may change errno
    if (::bind(fd_.get(), own.data(), own.length) < 0) nk::throw_errno(what);
  }

  void run() {
    while (true) {
      pollfd waiter{fd_.get(), POLLIN, 0};
      const int ready = ::poll(&waiter, 1, held_ ? 300 : -1);   // -1: wait without a limit
      if (ready < 0) nk::throw_errno("poll");
      if (ready == 0) {
        release();   // nobody came to overtake it
        continue;
      }
      if (const auto parcel = receive()) decide(*parcel);
    }
  }

 private:
  // One socket serves both directions: what the target says goes to the client that spoke
  // last, and everything else goes to the target.
  std::optional<Parcel> receive() {
    Parcel parcel;
    parcel.data.resize(65536);
    nk::SocketAddress from;
    from.length = sizeof from.storage;
    const ssize_t n = ::recvfrom(fd_.get(), parcel.data.data(), parcel.data.size(), 0,
                                 reinterpret_cast<sockaddr*>(&from.storage), &from.length);
    if (n < 0) nk::throw_errno("recvfrom");
    parcel.data.resize(static_cast<std::size_t>(n));
    if (from.to_string() == target_.to_string()) {
      if (!client_) return std::nullopt;
      std::cout << "  <- ";
      parcel.to = *client_;
    } else {
      std::cout << "  -> ";
      client_ = from;
      parcel.to = target_;
    }
    return parcel;
  }

  void decide(const Parcel& parcel) {
    const unsigned roll = dice_() % 100;   // 0 to 99
    if (roll < drop_) {
      std::cout << "dropped" << std::endl;
    } else if (roll < drop_ + twice_) {
      std::cout << "sent twice" << std::endl;
      send(parcel);
      send(parcel);
      release();
    } else if (roll < drop_ + twice_ + hold_ && !held_) {
      std::cout << "held back" << std::endl;
      held_ = parcel;
    } else {
      std::cout << "passed on" << std::endl;
      send(parcel);
      release();
    }
  }

  void release() {
    if (held_) send(*held_);
    held_.reset();
  }

  void send(const Parcel& parcel) {
    const std::string what = "send to " + parcel.to.to_string();
    if (::sendto(fd_.get(), parcel.data.data(), parcel.data.size(), 0, parcel.to.data(),
                 parcel.to.length) < 0) {
      nk::throw_errno(what);
    }
  }

  nk::UniqueFd fd_;
  nk::SocketAddress target_;
  std::optional<nk::SocketAddress> client_;
  std::optional<Parcel> held_;
  unsigned drop_, twice_, hold_;
  std::mt19937 dice_;   // a random number generator that repeats itself for the same seed
};

int main(int argc, char** argv) {
  if (argc < 7) {
    std::cerr << "usage: lossy_relay PORT TARGET-ADDRESS TARGET-PORT DROP DOUBLE HOLD [SEED]\n";
    return 2;
  }
  try {
    const auto number = [argv](int i) { return static_cast<unsigned>(std::stoul(argv[i])); };
    const nk::SocketAddress target =
        nk::resolve(argv[2], static_cast<std::uint16_t>(number(3)), SOCK_DGRAM).front();
    const std::uint32_t seed = argc > 7 ? number(7) : std::random_device{}();
    std::cout << "relay on 127.0.0.1:" << argv[1] << " to " << target.to_string() << std::endl;
    Relay(static_cast<std::uint16_t>(number(1)), target, number(4), number(5), number(6), seed).run();
  } catch (const std::exception& problem) {
    std::cerr << "lossy_relay: " << problem.what() << "\n";
    return 1;
  }
}
