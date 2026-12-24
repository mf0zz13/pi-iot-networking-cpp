// A bad network on demand. The proxy stands between a client and a server, passes every byte on,
// and spoils the journey in exactly the way that you order.
//
//   client  <-- TCP -->  [ up:   piece piece piece --> ]  <-- TCP -->  server
//                        [ down: <-- piece piece piece ]
//
// What arrives is cut into pieces, and every piece gets the time at which it may leave. One timer
// serves all of them. Only the timer's handler sends data or deletes a visitor: so no function of
// a connection is ever running while we destroy it (module 22, lesson 4).
#pragma once
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/epoll.h>
#include <sys/socket.h>

#include <algorithm>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <exception>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "nk/bytes.hpp"
#include "nk/connect.hpp"
#include "nk/connection.hpp"
#include "nk/error.hpp"
#include "nk/event_loop.hpp"
#include "nk/log.hpp"
#include "nk/nonblocking.hpp"
#include "nk/tcp_server.hpp"
#include "nk/timer.hpp"
#include "nk/unique_fd.hpp"

// GIVEN. The faults that last until you change them. They can be combined.
struct Faults {
  std::chrono::milliseconds delay{0};   // every piece leaves this much later than it arrived
  std::size_t chop = 0;                 // pieces of at most this many bytes, 1 ms apart; 0 = off
  std::size_t corrupt = 0;              // damages byte number N, 2N, 3N ... of a lane; 0 = off
  bool stall = false;                   // nothing passes; connections stay open; nothing is lost
  bool refuse = false;                  // nobody listens on the port; old visitors stay
};

// GIVEN. Changes the faults as an order says: "delay 200", "chop 1", "corrupt 1000", "stall",
// "refuse", or "clear" for a perfect network. Throws ParseError for anything else.
inline Faults changed(Faults faults, std::string_view order) {
  const std::size_t space = order.find(' ');
  const std::string_view word = order.substr(0, space);
  std::optional<std::size_t> number;
  if (space != std::string_view::npos) {
    const char* const end = order.data() + order.size();
    number.emplace(0);
    const auto [stopped, error] = std::from_chars(order.data() + space + 1, end, *number);
    if (error != std::errc{} || stopped != end || *number > 1'000'000) {
      throw nk::ParseError("a number from 0 to 1000000 should follow \"" + std::string(word) + "\"");
    }
  }
  if (word == "delay" && number) faults.delay = std::chrono::milliseconds(*number);
  else if (word == "chop" && number) faults.chop = *number;
  else if (word == "corrupt" && number) faults.corrupt = *number;
  else if (word == "stall" && !number) faults.stall = true;
  else if (word == "refuse" && !number) faults.refuse = true;
  else if (word == "clear" && !number) faults = Faults{};
  else throw nk::ParseError("unknown order \"" + std::string(order) + "\"");
  return faults;
}

// Flips the lowest bit of byte number `every`, 2 * every, 3 * every ... of a stream. `seen` counts
// the bytes of the stream so far, over all calls. every = 0 damages nothing, but still counts.
inline void damage(std::span<std::uint8_t> data, std::size_t every, std::uint64_t& seen) {
  for (std::uint8_t& byte : data) {
    ++seen;
    if (every != 0 && seen % every == 0) byte ^= 0x01;
  }
}

// Cuts data into pieces of at most `most` bytes. 0 means: one piece with everything.
inline std::vector<nk::Bytes> pieces_of(nk::ByteView data, std::size_t most) {
  std::vector<nk::Bytes> pieces;
  if (most == 0) most = data.size();
  while (!data.empty()) {
    const nk::ByteView piece = data.first(std::min(most, data.size()));
    pieces.emplace_back(piece.begin(), piece.end());
    data = data.subspan(piece.size());
  }
  return pieces;
}

class ChaosProxy {
 public:
  static constexpr std::size_t kMaxWaiting = 1 << 20;             // bytes in one lane
  static constexpr std::chrono::milliseconds kChopGap{1};         // between two chopped pieces
  static constexpr std::chrono::milliseconds kServerLimit{2000};  // to connect to the real server

  // GIVEN. Port 0: the kernel chooses one, see port().
  ChaosProxy(nk::EventLoop& loop, std::uint16_t port, std::string server, std::uint16_t server_port,
             std::string address = "127.0.0.1")
      : loop_(loop), address_(std::move(address)), server_(std::move(server)),
        server_port_(server_port), port_(port) {
    open_door();
    port_ = nk::local_port(door_.get());
    loop_.add(timer_.fd(), EPOLLIN, [this](std::uint32_t) {
      timer_.acknowledge();
      deliver();
    });
  }
  // GIVEN. Whoever is still here gets a polite end.
  ~ChaosProxy() {
    for (auto& [number, visitor] : visitors_) {
      visitor.client->close();
      visitor.server->close();
    }
    if (door_) loop_.remove(door_.get());
    loop_.remove(timer_.fd());
  }
  ChaosProxy(const ChaosProxy&) = delete;              // the handlers above point at this object
  ChaosProxy& operator=(const ChaosProxy&) = delete;

  std::uint16_t port() const { return port_; }
  std::size_t visitors() const { return visitors_.size(); }
  const Faults& faults() const { return faults_; }

  // Replaces all lasting faults. Pieces that already wait keep their time.
  void set(const Faults& faults) {
    faults_ = faults;
    if (faults_.refuse && door_) {
      loop_.remove(door_.get());
      door_.reset();
    } else if (!faults_.refuse && !door_) {
      open_door();
    }
    wake();   // after a stall, there may be a lot to deliver
  }

  // GIVEN. Ends every connection at once, in both directions, with a reset. What waits here is lost.
  void cut() {
    for (auto& [number, visitor] : visitors_) reset(visitor);
    visitors_.clear();
  }

 private:
  using Clock = std::chrono::steady_clock;

  struct Piece {
    Clock::time_point leaves;
    nk::Bytes data;
  };
  // One direction of one visitor.
  struct Lane {
    std::deque<Piece> waiting;
    std::size_t waiting_bytes = 0;
    std::uint64_t seen = 0;        // bytes that have arrived, for damage() and for the log
  };
  struct Visitor {
    std::shared_ptr<nk::Connection> client, server;
    Lane up, down;                 // client -> server, server -> client
  };

  // GIVEN.
  void open_door() {
    door_ = nk::tcp_listen(port_, address_);
    nk::set_nonblocking(door_.get());
    loop_.add(door_.get(), EPOLLIN, [this](std::uint32_t) { welcome(); });
  }

  // GIVEN. deliver() runs on the next turn of the loop.
  void wake() { timer_.arm(std::chrono::milliseconds(0)); }

  // Somebody is at the door. We need a second connection, to the real server. If the server does not
  // answer, the visitor is sent away, and the proxy goes on.
  void welcome() {
    try {
      nk::Accepted client = nk::tcp_accept(door_.get());
      nk::UniqueFd server = nk::tcp_connect_timeout(server_, server_port_, kServerLimit);
      const unsigned number = ++last_number_;
      Visitor visitor;
      visitor.client = connect_lane(std::move(client.fd), number, &Visitor::up);
      visitor.server = connect_lane(std::move(server), number, &Visitor::down);
      visitors_.emplace(number, std::move(visitor));
      nk::log(nk::LogLevel::Info, "visitor " + std::to_string(number) + " from " + client.peer.to_string());
    } catch (const std::system_error& problem) {
      if (problem.code().value() == EAGAIN) return;     // the visitor left before we looked
      nk::log(nk::LogLevel::Warning, std::string("visitor sent away: ") + problem.what());
    } catch (const std::exception& problem) {           // the server's name cannot be looked up
      nk::log(nk::LogLevel::Warning, std::string("visitor sent away: ") + problem.what());
    }
  }

  // GIVEN. Everything that arrives on fd goes into this lane of the visitor. The handlers know the
  // visitor by number and not by address: when it is gone, the search simply finds nothing.
  std::shared_ptr<nk::Connection> connect_lane(nk::UniqueFd fd, unsigned number, Lane Visitor::*lane) {
    // Without this, the kernel collects small pieces and sends them together, to save packets
    // (Nagle's algorithm). It would undo the work of "chop".
    const int on = 1;
    if (::setsockopt(fd.get(), IPPROTO_TCP, TCP_NODELAY, &on, sizeof on) < 0) nk::throw_errno("TCP_NODELAY");
    return nk::Connection::create(
        loop_, std::move(fd),
        [this, number, lane](nk::Connection&, nk::ByteView data) {
          const auto found = visitors_.find(number);
          if (found != visitors_.end()) arrived(found->second.*lane, data);
        },
        [this](nk::Connection&) { wake(); });   // the end is handled in deliver(), too
  }

  // Puts data into a lane: damaged and chopped if ordered, with the time to leave on every piece.
  void arrived(Lane& lane, nk::ByteView data) {
    nk::Bytes bytes(data.begin(), data.end());
    damage(bytes, faults_.corrupt, lane.seen);
    auto leaves = Clock::now() + faults_.delay;
    if (faults_.chop != 0 && !lane.waiting.empty()) {
      leaves = std::max(leaves, lane.waiting.back().leaves + kChopGap);
    }
    for (nk::Bytes& piece : pieces_of(bytes, faults_.chop)) {
      lane.waiting_bytes += piece.size();
      lane.waiting.push_back({leaves, std::move(piece)});
      leaves += kChopGap;
    }
    wake();
  }

  // GIVEN. Sends every piece whose time has come, ends what has ended, and sets the timer for the rest.
  void deliver() {
    const auto now = Clock::now();
    std::optional<Clock::time_point> next;
    for (auto it = visitors_.begin(); it != visitors_.end();) {
      Visitor& visitor = it->second;
      if (visitor.up.waiting_bytes > kMaxWaiting || visitor.down.waiting_bytes > kMaxWaiting) {
        nk::log(nk::LogLevel::Warning, "visitor " + std::to_string(it->first) + ": too much is waiting, cut");
        reset(visitor);
      }
      if (!faults_.stall) {
        for (const auto time : {advance(visitor.up, *visitor.client, *visitor.server, now),
                                advance(visitor.down, *visitor.server, *visitor.client, now)}) {
          if (time && (!next || *time < *next)) next = time;
        }
      }
      if (visitor.client->fd() < 0 && visitor.server->fd() < 0) {
        nk::log(nk::LogLevel::Info, "visitor " + std::to_string(it->first) + " is gone, " +
                                        std::to_string(visitor.up.seen) + " bytes up, " +
                                        std::to_string(visitor.down.seen) + " down");
        it = visitors_.erase(it);
      } else {
        ++it;
      }
    }
    if (next) timer_.arm(std::max(std::chrono::ceil<std::chrono::milliseconds>(*next - now),
                                  std::chrono::milliseconds(0)));
  }

  // One lane: sends what is due, and returns the time of the next piece. If the source has ended
  // and the lane is empty, the end itself has arrived at the front, and is passed on.
  std::optional<Clock::time_point> advance(Lane& lane, nk::Connection& from, nk::Connection& to,
                                           Clock::time_point now) {
    while (!lane.waiting.empty() && lane.waiting.front().leaves <= now) {
      to.send(lane.waiting.front().data);
      lane.waiting_bytes -= lane.waiting.front().data.size();
      lane.waiting.pop_front();
    }
    if (!lane.waiting.empty()) return lane.waiting.front().leaves;
    if (!from.open()) to.close_after_flush();
    return std::nullopt;
  }

  // Both ends get a reset instead of a polite end.
  void reset(Visitor& visitor) {
    for (nk::Connection* side : {visitor.client.get(), visitor.server.get()}) {
      if (side->fd() < 0) continue;         // closed already
      const linger at_once{1, 0};   // on close: wait 0 seconds, throw everything away, send RST
      ::setsockopt(side->fd(), SOL_SOCKET, SO_LINGER, &at_once, sizeof at_once);
      side->close();
    }
  }

  nk::EventLoop& loop_;
  std::string address_, server_;
  std::uint16_t server_port_, port_;
  Faults faults_;
  nk::UniqueFd door_;                       // empty while we refuse
  nk::TimerFd timer_;
  std::map<unsigned, Visitor> visitors_;
  unsigned last_number_ = 0;
};
