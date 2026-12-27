// The same three messages through TCP and through UDP. What does each receive return?
#include <sys/socket.h>

#include <array>
#include <chrono>
#include <iostream>
#include <string>
#include <thread>

#include "nk/address.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"
#include "nk/unique_fd.hpp"

const std::array<const char*, 3> messages{"red on", "green off", "yellow on"};

void show(const char* what, nk::ByteView data) {
  std::cout << what << data.size() << " bytes: [" << nk::to_text(data) << "]\n";
}

void through_tcp() {
  const nk::UniqueFd listener = nk::tcp_listen(0);
  const nk::UniqueFd sender = nk::tcp_connect("127.0.0.1", nk::local_port(listener.get()));
  const nk::Accepted receiver = nk::tcp_accept(listener.get());
  for (const char* message : messages) nk::send_all(sender.get(), nk::as_bytes(message));
  std::this_thread::sleep_for(std::chrono::milliseconds(100));

  std::array<std::uint8_t, 64> buffer{};
  const std::size_t n = nk::recv_some(receiver.fd.get(), buffer);
  show("TCP: ", nk::ByteView(buffer).first(n));
}

// Takes one datagram and prints it. Returns the address of its sender.
nk::SocketAddress receive_one(int fd, std::span<std::uint8_t> buffer) {
  nk::SocketAddress from;
  from.length = sizeof from.storage;   // in: the space we have. out: the size of the address
  const ssize_t n = ::recvfrom(fd, buffer.data(), buffer.size(), 0,
                               reinterpret_cast<sockaddr*>(&from.storage), &from.length);
  if (n < 0) nk::throw_errno("recvfrom");
  show("UDP: ", buffer.first(static_cast<std::size_t>(n)));
  return from;
}

void through_udp() {
  // The receiver has a fixed address. No listen(), no accept().
  const nk::UniqueFd receiver(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!receiver) nk::throw_errno("socket");
  const nk::SocketAddress any_port = nk::resolve("127.0.0.1", 0, SOCK_DGRAM).front();
  if (::bind(receiver.get(), any_port.data(), any_port.length) < 0) nk::throw_errno("bind");
  const nk::SocketAddress to =
      nk::resolve("127.0.0.1", nk::local_port(receiver.get()), SOCK_DGRAM).front();

  // The sender needs no address of its own, and no connect().
  const nk::UniqueFd sender(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!sender) nk::throw_errno("socket");
  // The text is ready before the call. Made after a failure, it could change errno.
  const std::string what = "send to " + to.to_string();
  const auto send = [&](nk::ByteView data) {
    if (::sendto(sender.get(), data.data(), data.size(), 0, to.data(), to.length) < 0) {
      nk::throw_errno(what);
    }
  };
  for (const char* message : messages) send(nk::as_bytes(message));
  send(nk::as_bytes(""));   // a datagram without content is legal

  std::array<std::uint8_t, 64> buffer{};
  receive_one(receiver.get(), std::span(buffer).first(5));   // too small on purpose
  receive_one(receiver.get(), buffer);
  receive_one(receiver.get(), buffer);
  const nk::SocketAddress from = receive_one(receiver.get(), buffer);
  std::cout << "the last one came from " << from.to_string() << ", the sender's port is "
            << nk::local_port(sender.get()) << "\n";
}

int main() {
  try {
    through_tcp();
    through_udp();
  } catch (const std::exception& problem) {
    std::cerr << "three_messages: " << problem.what() << "\n";
    return 1;
  }
}
