// M13 — one client of an event-loop server, with an output buffer.
#pragma once
#include <sys/epoll.h>
#include <sys/socket.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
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
    // TODO 5: add the connection's descriptor to the loop, with connection->interest_ as the
    //         events. The handler passes its events on to connection->handle(), and it captures
    //         what it needs so that the LOOP keeps this connection alive. Then return it.
    throw std::logic_error("TODO 5: Connection::create, descriptor " + std::to_string(connection->fd()));
  }

  // Never waits. What the kernel does not take now is kept and sent when the socket has room.
  // A peer that reads too slowly would make that buffer grow for ever, so above max_buffered
  // the connection is closed. Ignored if the connection is not open.
  void send(ByteView data) {
    // TODO 7: - Not open: do nothing.
    //         - Nothing queued in output_ and data is not empty: try write_nonblocking() at
    //           once. Closed → return fail(). Otherwise carry on with the bytes it left over.
    //         - The rest would make output_ larger than max_buffered_: return fail().
    //           Exactly max_buffered_ bytes are still allowed.
    //         - Put the rest at the END of output_, then update_interest().
    throw std::logic_error("TODO 7: Connection::send, " + std::to_string(data.size()) + " bytes");
  }

  // Closes now. Output that has not been sent is lost.
  void close() {
    // TODO 6: in this order:
    //         - Already Closed: return. Otherwise set the state to Closed.
    //         - Take a share of this object, so that it lives to the end of the function.
    //         - Remove the descriptor from the loop, and clear output_.
    //         - Call on_close_ with this connection, if there is one. fd() must still work.
    //         - Close the descriptor.
    throw std::logic_error("TODO 6: Connection::close, descriptor " + std::to_string(fd_.get()));
  }

  // GIVEN. Sends what is still in the buffer, then closes. Nothing more is read.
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

  // GIVEN. The loop calls this, through the handler from create().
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

  // GIVEN. One read per turn. A client that sends without a pause must not starve the others; the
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

  // The loop says that the socket has room again.
  void write_output() {
    // TODO 8: - If output_ is not empty, offer it to write_nonblocking(). Closed → return close().
    //           Otherwise erase the bytes it took from the FRONT of output_.
    //         - If output_ is empty now and the state is Flushing, we are done: return close().
    //         - Otherwise update_interest().
    throw std::logic_error("TODO 8: Connection::write_output, " + std::to_string(output_.size()) + " bytes");
  }

  // GIVEN. Ask for EPOLLOUT only while there is something to write. A socket nearly always has room,
  // so asking all the time would make the loop spin at 100 % CPU.
  void update_interest() {
    std::uint32_t wanted = 0;
    if (state_ == State::Open) wanted |= EPOLLIN;
    if (!output_.empty()) wanted |= EPOLLOUT;
    if (wanted == interest_) return;
    loop_.modify(fd_.get(), wanted);
    interest_ = wanted;
  }

  // GIVEN. send() must not call on_close directly. Think of a chat server that sends to every client in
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
