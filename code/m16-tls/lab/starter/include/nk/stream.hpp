// Lab 16 — TODO 1 is in this file.
// M16 — "something you can read from and write to", with or without encryption.
#pragma once
#include <cstddef>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <utility>

#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

// Code that speaks a protocol (such as MQTT) uses a Stream and need not know whether TLS is
// underneath. All calls block. If the socket has a timeout (set_io_timeout) and it runs out,
// they throw system_error EAGAIN, exactly like recv_some() and send_all().
struct Stream {
  virtual ~Stream() = default;

  // Waits for data and returns how many bytes arrived, at least 1. 0 = the peer closed properly.
  virtual std::size_t read_some(std::span<std::uint8_t> buffer) = 0;

  // Returns when all of the data has been handed to the kernel.
  virtual void write_all(ByteView data) = 0;

  // For poll() and EventLoop. Do not read from it directly.
  virtual int fd() const = 0;

  // True if the stream itself still holds data that read_some() would return at once. poll()
  // sees only the socket and cannot know about it: keep reading until this is false, and only
  // then wait.
  virtual bool has_pending() const { return false; }
};

class TcpStream : public Stream {
 public:
  explicit TcpStream(UniqueFd fd) : fd_(std::move(fd)) {}

  std::size_t read_some(std::span<std::uint8_t> buffer) override {
    // TODO 1: the plain stream encrypts nothing. Give each of the three functions one line: module
    //         07 has already done the work in recv_some() and send_all().
    (void)buffer;   // delete this line
    throw std::logic_error("TODO 1: TcpStream::read_some");
  }
  void write_all(ByteView data) override {
    (void)data;     // delete this line
    throw std::logic_error("TODO 1: TcpStream::write_all");
  }
  int fd() const override { throw std::logic_error("TODO 1: TcpStream::fd"); }

 private:
  UniqueFd fd_;
};

}  // namespace nk
