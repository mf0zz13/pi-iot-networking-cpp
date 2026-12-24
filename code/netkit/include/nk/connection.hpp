// M13 — one client of an event-loop server, with an output buffer.
#pragma once
#include <sys/epoll.h>
#include <sys/socket.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <utility>

#include "nk/bytes.hpp"
#include "nk/event_loop.hpp"
#include "nk/nonblocking.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

// Who keeps a Connection alive? The event loop does: the handler that create() registers holds
// a shared_ptr, until the connection is closed. You may drop the pointer that create() returns,
// or keep it to send data later. The EventLoop must live longer than its connections.
//
// Handlers get the connection as an argument. Do not capture its shared_ptr in them: the
// connection would own itself and never be destroyed.
//
// An exception that leaves a handler comes out of EventLoop::run_once() and would stop the whole
// server. Catch ParseError inside on_data and close that one client instead.
class Connection : public std::enable_shared_from_this<Connection> {
 public:
  using DataHandler = std::function<void(Connection&, ByteView)>;
  using CloseHandler = std::function<void(Connection&)>;

  // on_close runs exactly once, however the connection ends (unless the loop itself is destroyed
  // first). fd() is still valid inside it, so it can be used to find the client in a map.
  static std::shared_ptr<Connection> create(EventLoop& loop, UniqueFd fd, DataHandler on_data,
                                            CloseHandler on_close,
                                            std::size_t max_buffered = 1 << 20) {
    set_nonblocking(fd.get());
    // Not make_shared: it cannot reach the private constructor.
    std::shared_ptr<Connection> connection(new Connection(
        loop, std::move(fd), std::move(on_data), std::move(on_close), max_buffered));
    loop.add(connection->fd(), connection->interest_,
             [connection](std::uint32_t events) { connection->handle(events); });
    return connection;
  }

  // Never waits. What the kernel does not take now is kept and sent when the socket has room.
  // A peer that reads too slowly would make that buffer grow for ever, so above max_buffered
  // the connection is closed. Ignored if the connection is not open.
  void send(ByteView data) {
    if (state_ != State::Open) return;
    if (output_.empty() && !data.empty()) {   // nothing is queued, so we may not overtake anything
      const IoResult result = write_nonblocking(fd_.get(), data);
      if (result.status == IoStatus::Closed) return fail();
      data = data.subspan(result.count);
    }
    if (data.size() > max_buffered_ - output_.size()) return fail();
    output_.insert(output_.end(), data.begin(), data.end());
    update_interest();
  }

  // Closes now. Output that has not been sent is lost.
  void close() {
    if (state_ == State::Closed) return;
    state_ = State::Closed;
    // remove() destroys the handler, and with it perhaps the last shared_ptr to this object.
    // This one keeps us alive to the end of the function.
    const auto self = shared_from_this();
    loop_.remove(fd_.get());
    output_.clear();
    if (on_close_) on_close_(*this);
    fd_.reset();
  }

  // Sends what is still in the buffer, then closes. Nothing more is read.
  void close_after_flush() {
    if (state_ != State::Open) return;
    if (output_.empty()) return close();
    state_ = State::Flushing;
    update_interest();
  }

  int fd() const { return fd_.get(); }
  bool open() const { return state_ == State::Open; }   // true = send() still does something
  std::size_t buffered() const { return output_.size(); }

 private:
  enum class State {
    Open,
    Flushing,   // close_after_flush(): only output is left to do
    Failed,     // broken, and the loop will call close() on its next turn
    Closed
  };

  Connection(EventLoop& loop, UniqueFd fd, DataHandler on_data, CloseHandler on_close,
             std::size_t max_buffered)
      : loop_(loop), fd_(std::move(fd)), on_data_(std::move(on_data)),
        on_close_(std::move(on_close)), max_buffered_(max_buffered) {}

  void handle(std::uint32_t events) {
    if (state_ == State::Failed) return close();
    // A hang-up or an error counts as "readable" and "writable": the read or write that we try
    // next tells us exactly what is wrong.
    const bool broken = events & (EPOLLHUP | EPOLLERR);
    if (state_ == State::Open && (broken || events & EPOLLIN)) read_input();
    if ((state_ == State::Open || state_ == State::Flushing) && (broken || events & EPOLLOUT)) {
      write_output();
    }
  }

  // One read per turn. A client that sends without a pause must not starve the others; the
  // loop is level-triggered, so it will report the rest again.
  void read_input() {
    std::array<std::uint8_t, 16 * 1024> buffer;
    const IoResult result = read_nonblocking(fd_.get(), buffer);
    if (result.status == IoStatus::Ok) {
      if (on_data_) on_data_(*this, ByteView(buffer).first(result.count));
    } else if (result.status == IoStatus::Closed) {
      // The peer has finished sending, but may still be waiting for our answer.
      close_after_flush();
    }
  }

  void write_output() {
    if (!output_.empty()) {
      const IoResult result = write_nonblocking(fd_.get(), output_);
      if (result.status == IoStatus::Closed) return close();
      output_.erase(output_.begin(), output_.begin() + static_cast<std::ptrdiff_t>(result.count));
    }
    if (output_.empty() && state_ == State::Flushing) return close();
    update_interest();
  }

  // Ask for EPOLLOUT only while there is something to write. A socket nearly always has room,
  // so asking all the time would make the loop spin at 100 % CPU.
  void update_interest() {
    std::uint32_t wanted = 0;
    if (state_ == State::Open) wanted |= EPOLLIN;
    if (!output_.empty()) wanted |= EPOLLOUT;
    if (wanted == interest_) return;
    loop_.modify(fd_.get(), wanted);
    interest_ = wanted;
  }

  // send() must not call on_close directly. Think of a chat server that sends to every client in
  // a map while on_close erases from the same map. Instead we shut the socket down, which makes
  // epoll report a hang-up, and close() runs from the loop.
  void fail() {
    state_ = State::Failed;
    output_.clear();
    ::shutdown(fd_.get(), SHUT_RDWR);
  }

  EventLoop& loop_;
  UniqueFd fd_;
  DataHandler on_data_;
  CloseHandler on_close_;
  std::size_t max_buffered_;
  Bytes output_;                       // accepted by send(), not yet by the kernel
  std::uint32_t interest_ = EPOLLIN;   // what epoll is watching for at the moment
  State state_ = State::Open;
};

}  // namespace nk
