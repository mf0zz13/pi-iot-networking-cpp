// M17 — an MQTT 3.1.1 client: publish/subscribe with QoS 0 and 1.
#pragma once
#include <poll.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

#include "nk/bytes.hpp"
#include "nk/connect.hpp"
#include "nk/nonblocking.hpp"
#include "nk/stream.hpp"
#include "nk/tcp.hpp"

namespace nk {

// The {} lets you leave fields out, as in MqttOptions{.client_id = "bench"}, without a warning.
struct MqttMessage {
  std::string topic{};
  Bytes payload{};
  int qos = 0;           // 0 = at most once, 1 = at least once
  bool retain = false;   // published with it: the broker keeps it for future subscribers
};

struct MqttOptions {
  std::string client_id{};   // unique per broker: a second client with this id kicks out the first
  std::string username{}, password{};
  std::chrono::seconds keep_alive{30};   // 0 switches off the pings, and dead-broker detection too
  bool clean_session = true;
  std::optional<MqttMessage> will{};     // the broker publishes it if we vanish
};

// One packet as it is on the wire, already cut out of the stream.
struct MqttPacket {
  std::uint8_t type;    // the upper 4 bits of the first byte: 3 = PUBLISH
  std::uint8_t flags;   // the lower 4 bits
  Bytes body;
};

namespace mqtt_type {
inline constexpr std::uint8_t Connect = 1, Connack = 2, Publish = 3, Puback = 4, Pubrel = 6,
                              Subscribe = 8, Suback = 9, Unsubscribe = 10, Pingreq = 12,
                              Pingresp = 13, Disconnect = 14;
}

namespace detail {

inline constexpr std::size_t kMaxMqttLength = 268'435'455;       // what 4 length bytes can say
inline constexpr std::size_t kMaxMqttIncoming = 1024 * 1024;     // what we are willing to store

// '+' stands alone in its level, '#' stands alone in the last level.
inline bool valid_topic_filter(std::string_view filter) {
  if (filter.empty() || filter.find('\0') != std::string_view::npos) return false;
  for (std::size_t i = 0; i < filter.size(); ++i) {
    if (filter[i] != '+' && filter[i] != '#') continue;
    const bool starts_level = i == 0 || filter[i - 1] == '/';
    const bool at_end = i + 1 == filter.size();
    const bool ends_level = at_end || (filter[i] == '+' && filter[i + 1] == '/');
    if (!starts_level || !ends_level) return false;
  }
  return true;
}

// Wildcards are for subscribers. A message always has one exact topic.
inline bool valid_topic(std::string_view topic) {
  constexpr std::string_view forbidden("+#\0", 3);
  return !topic.empty() && topic.find_first_of(forbidden) == std::string_view::npos;
}

inline void check(bool fine, const char* problem) {
  if (!fine) throw std::invalid_argument(std::string("MQTT: ") + problem);
}

// Text and binary fields: two bytes of length, then the content.
inline void add_field(ByteWriter& out, ByteView content) {
  check(content.size() <= 0xFFFF, "a field is longer than 65535 bytes");
  out.u16(static_cast<std::uint16_t>(content.size())).bytes(content);
}

}  // namespace detail

// The length in 1 to 4 bytes. Each byte carries 7 bits, the lowest first, and its top bit says
// "more follows". A short packet, which is the usual case, pays only one byte for it.
inline Bytes encode_remaining_length(std::size_t length) {
  detail::check(length <= detail::kMaxMqttLength, "packet is too long");
  Bytes out;
  do {
    std::uint8_t byte = length % 128;
    length /= 128;
    if (length > 0) byte |= 0x80;
    out.push_back(byte);
  } while (length > 0);
  return out;
}

namespace detail {

inline Bytes mqtt_packet(std::uint8_t type, std::uint8_t flags, ByteView body) {
  return ByteWriter()
      .u8(static_cast<std::uint8_t>(type << 4 | flags))
      .bytes(encode_remaining_length(body.size()))
      .bytes(body)
      .take();
}

}  // namespace detail

inline Bytes encode_connect(const MqttOptions& options) {
  const bool has_user = !options.username.empty();
  const bool has_password = !options.password.empty();
  detail::check(has_user || !has_password, "a password needs a user name");
  detail::check(options.keep_alive.count() >= 0 && options.keep_alive.count() <= 0xFFFF,
                "keep-alive must be 0 to 65535 seconds");

  std::uint8_t flags = 0;
  if (options.clean_session) flags |= 0x02;
  if (const auto& will = options.will) {
    detail::check(detail::valid_topic(will->topic), "bad will topic");
    detail::check(will->qos == 0 || will->qos == 1, "QoS must be 0 or 1");
    flags |= 0x04;
    if (will->qos == 1) flags |= 0x08;
    if (will->retain) flags |= 0x20;
  }
  if (has_password) flags |= 0x40;
  if (has_user) flags |= 0x80;

  ByteWriter body;
  detail::add_field(body, as_bytes("MQTT"));
  body.u8(4).u8(flags);   // 4 is the code for version 3.1.1
  body.u16(static_cast<std::uint16_t>(options.keep_alive.count()));
  detail::add_field(body, as_bytes(options.client_id));
  // The broker finds out from the flags which of these fields are there.
  if (options.will) {
    detail::add_field(body, as_bytes(options.will->topic));
    detail::add_field(body, options.will->payload);
  }
  if (has_user) detail::add_field(body, as_bytes(options.username));
  if (has_password) detail::add_field(body, as_bytes(options.password));
  return detail::mqtt_packet(mqtt_type::Connect, 0, body.view());
}

// The packet id is sent only with QoS 1; for QoS 0 it is ignored.
inline Bytes encode_publish(const MqttMessage& message, std::uint16_t packet_id) {
  detail::check(detail::valid_topic(message.topic), "cannot publish to an empty or wildcard topic");
  detail::check(message.qos == 0 || message.qos == 1, "QoS must be 0 or 1");
  detail::check(message.qos == 0 || packet_id != 0, "packet id 0 is not allowed");
  std::uint8_t flags = 0;
  if (message.retain) flags |= 0x01;
  if (message.qos == 1) flags |= 0x02;
  ByteWriter body;
  detail::add_field(body, as_bytes(message.topic));
  if (message.qos == 1) body.u16(packet_id);
  body.bytes(message.payload);   // no length: it is all that remains of the packet
  return detail::mqtt_packet(mqtt_type::Publish, flags, body.view());
}

inline Bytes encode_subscribe(std::uint16_t id, const std::string& filter, int qos) {
  detail::check(id != 0, "packet id 0 is not allowed");
  detail::check(detail::valid_topic_filter(filter), "bad topic filter");
  detail::check(qos == 0 || qos == 1, "QoS must be 0 or 1");
  ByteWriter body;
  body.u16(id);
  detail::add_field(body, as_bytes(filter));
  body.u8(static_cast<std::uint8_t>(qos));
  return detail::mqtt_packet(mqtt_type::Subscribe, 0x02, body.view());   // the standard fixes 0x02
}

inline Bytes encode_puback(std::uint16_t id) {
  return detail::mqtt_packet(mqtt_type::Puback, 0, ByteWriter().u16(id).view());
}
inline Bytes encode_pingreq() { return detail::mqtt_packet(mqtt_type::Pingreq, 0, {}); }
inline Bytes encode_disconnect() { return detail::mqtt_packet(mqtt_type::Disconnect, 0, {}); }

// Cuts packets out of the byte stream. After every feed(), call next() until it returns nullopt.
// Throws ParseError if the stream makes no sense; the connection is useless after that.
class MqttDecoder {
 public:
  void feed(ByteView data) {
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(position_));
    position_ = 0;
    buffer_.insert(buffer_.end(), data.begin(), data.end());
  }

  std::optional<MqttPacket> next() {
    ByteReader in(ByteView(buffer_).subspan(position_));
    if (in.remaining() < 2) return std::nullopt;
    const std::uint8_t first = in.u8();
    std::size_t length = 0;
    for (int shift = 0;; shift += 7) {
      // Without this limit a hostile peer could send "more follows" for ever, and shift past
      // the end of the integer.
      if (shift > 21) throw ParseError("MQTT: length has more than 4 bytes");
      if (in.remaining() == 0) return std::nullopt;
      const std::uint8_t byte = in.u8();
      length |= static_cast<std::size_t>(byte & 0x7F) << shift;
      if ((byte & 0x80) == 0) break;
    }
    // Decide this before the body arrives, not after we have stored it.
    if (length > detail::kMaxMqttIncoming) throw ParseError("MQTT: packet is too big");
    MqttPacket packet{static_cast<std::uint8_t>(first >> 4),
                      static_cast<std::uint8_t>(first & 0x0F), {}};
    check_header(packet);
    if (in.remaining() < length) return std::nullopt;
    const ByteView body = in.bytes(length);
    packet.body.assign(body.begin(), body.end());
    position_ += in.position();
    return packet;
  }

 private:
  static void check_header(const MqttPacket& packet) {
    if (packet.type < 1 || packet.type > 14) throw ParseError("MQTT: unknown packet type");
    if (packet.type == mqtt_type::Publish) return;   // its flags carry QoS and retain
    const bool has_two = packet.type == mqtt_type::Pubrel || packet.type == mqtt_type::Subscribe ||
                         packet.type == mqtt_type::Unsubscribe;
    if (packet.flags != (has_two ? 2 : 0)) throw ParseError("MQTT: bad packet flags");
  }

  Bytes buffer_;                // received ...
  std::size_t position_ = 0;    // ... and decoded up to here
};

// Returns the message and its packet id, which is 0 for QoS 0.
inline std::pair<MqttMessage, std::uint16_t> parse_publish(const MqttPacket& packet) {
  if (packet.type != mqtt_type::Publish) throw ParseError("MQTT: not a PUBLISH packet");
  MqttMessage message;
  message.retain = packet.flags & 0x01;
  message.qos = packet.flags >> 1 & 0x03;
  if (message.qos > 1) throw ParseError("MQTT: only QoS 0 and 1 are supported");

  ByteReader in(packet.body);
  message.topic = to_text(in.bytes(in.u16()));
  if (!detail::valid_topic(message.topic)) throw ParseError("MQTT: bad topic");
  const std::uint16_t id = message.qos == 1 ? in.u16() : std::uint16_t{0};
  if (message.qos == 1 && id == 0) throw ParseError("MQTT: packet id 0");
  const ByteView payload = in.bytes(in.remaining());
  message.payload.assign(payload.begin(), payload.end());
  return {std::move(message), id};
}

// Does a message with this topic belong to a subscription with this filter?
// '+' matches exactly one level. '#' matches the level above it and everything below that.
inline bool topic_matches(std::string_view filter, std::string_view topic) {
  if (!detail::valid_topic_filter(filter) || !detail::valid_topic(topic)) return false;
  // Topics such as $SYS/... belong to the broker. A filter must ask for them by name.
  if (topic[0] == '$' && (filter[0] == '+' || filter[0] == '#')) return false;

  while (true) {
    const std::size_t filter_end = std::min(filter.find('/'), filter.size());
    const std::size_t topic_end = std::min(topic.find('/'), topic.size());
    const std::string_view level = filter.substr(0, filter_end);
    if (level == "#") return true;
    if (level != "+" && level != topic.substr(0, topic_end)) return false;

    const bool filter_done = filter_end == filter.size();
    const bool topic_done = topic_end == topic.size();
    if (filter_done) return topic_done;
    filter.remove_prefix(filter_end + 1);
    if (topic_done) return filter == "#";   // "a/#" also matches "a"
    topic.remove_prefix(topic_end + 1);
  }
}

// One MQTT session over one connected Stream. When anything throws, the session is over: destroy
// the client, connect again (see Backoff) and create a new one. Use it from one thread.
//
// Destroying a client WITHOUT disconnect() makes the broker publish the will. That is right
// after a failure, and wrong for a planned stop.
class MqttClient {
 public:
  using Handler = std::function<void(const MqttMessage&)>;

  MqttClient(std::unique_ptr<Stream> stream, MqttOptions options)
      : stream_(std::move(stream)), options_(std::move(options)) {
    detail::check(stream_ != nullptr, "MqttClient needs a stream");
  }

  // Set the handlers before connect(): messages can arrive right after the broker's answer.
  // Handlers may call publish(), subscribe() and disconnect().
  void on_message(Handler handler) { on_message_ = std::move(handler); }
  void on_ack(std::function<void(std::uint16_t)> handler) { on_ack_ = std::move(handler); }

  // Introduces us and waits for the broker's answer. `timeout` is also the limit for later
  // answers to subscribe(), and for a write that cannot make progress.
  void connect(std::chrono::milliseconds timeout = std::chrono::seconds(5)) {
    if (last_sent_ != Clock::time_point{}) throw std::logic_error("MQTT: connect() only once");
    answer_timeout_ = timeout;
    set_io_timeout(stream().fd(), timeout);
    last_received_ = Clock::now();
    write(encode_connect(options_));
    wait_until("CONNACK", [this] { return connected_; });
  }

  // Returns the packet id; on_ack reports the same id when the broker has taken responsibility
  // for the message. With QoS 0 there is no answer, and the id is 0.
  std::uint16_t publish(const MqttMessage& message) {
    require_connected();
    if (message.qos == 0) {
      write(encode_publish(message, 0));
      return 0;
    }
    const std::uint16_t id = next_packet_id();
    write(encode_publish(message, id));
    unacked_.insert(id);
    return id;
  }

  // Waits until the broker has confirmed, so after this no message can be missed. Messages that
  // arrive in the meantime go to the handler. Throws std::runtime_error if the broker refuses.
  void subscribe(const std::string& filter, int qos = 0) {
    require_connected();
    const std::uint16_t id = next_packet_id();
    write(encode_subscribe(id, filter, qos));
    subscribing_[id] = std::nullopt;
    wait_until("SUBACK", [this, id] { return subscribing_[id].has_value(); });
    const std::uint8_t code = *subscribing_[id];
    subscribing_.erase(id);
    if (code > 1) throw std::runtime_error("MQTT: broker refused to subscribe us to " + filter);
  }

  // For programs without an event loop: call it again and again. Waits at most `timeout` for
  // input and handles it. Sends the keep-alive pings, also in the middle of a long wait.
  void poll(std::chrono::milliseconds timeout) {
    require_connected();
    const auto deadline = Clock::now() + timeout;
    do {
      // Look at the input before the clock. The answer to our ping may have been waiting here
      // while the program was busy with something else.
      if (readable(std::min(deadline, next_tick()))) {
        process_readable();
        if (connected_) tick();
        return;
      }
      tick();
    } while (Clock::now() < deadline);
  }

  // For event loops: call it when fd() is readable. Never waits for input.
  void process_readable() {
    std::array<std::uint8_t, 4096> buffer;
    do {
      const std::optional<std::size_t> count = read_available(buffer);
      if (!count) break;
      if (*count == 0) throw std::runtime_error("MQTT: broker closed the connection");
      last_received_ = Clock::now();
      decoder_.feed(std::span(buffer).first(*count));
      // epoll cannot see data that the stream has already buffered, and might never call us
      // again. So empty the stream first.
    } while (stream().has_pending());

    // A handler may call disconnect(), so check that we still have a stream.
    while (stream_) {
      const std::optional<MqttPacket> packet = decoder_.next();
      if (!packet) break;
      handle(*packet);
    }
  }

  // For event loops: call it about once per second (or more often than keep_alive / 4). Sends a
  // ping when it is time, and throws std::runtime_error if the last one was never answered.
  //
  // TCP alone would not notice a dead broker for many minutes. The ping makes sure that there is
  // an answer to wait for. We look at the last thing we sent and the last thing we received,
  // take the OLDER of the two, ping when it is half a keep-alive old, and give the broker the other
  // half to answer.
  void tick() {
    require_connected();
    if (Clock::now() < next_tick()) return;
    if (ping_sent_) {
      // Perhaps the answer is already here, behind other messages, and we are the ones who are
      // late. Read everything before we blame the broker.
      while (ping_sent_ && connected_ && readable(Clock::now())) process_readable();
      if (ping_sent_ && connected_) throw std::runtime_error("MQTT: broker stopped answering");
      return;
    }
    write(encode_pingreq());
    ping_sent_ = last_sent_;
  }

  int fd() const { return stream_ ? stream_->fd() : -1; }

  // How many QoS 1 messages the broker has not confirmed yet.
  std::size_t unacked() const { return unacked_.size(); }

  // Says goodbye, so that the broker does not publish the will, and closes the connection. Never
  // throws: if the broker has already gone, there is nobody to say goodbye to.
  void disconnect() {
    try {
      require_connected();
      write(encode_disconnect());
      // Let the broker close first. If we closed while something from it was still unread, the
      // kernel would send a reset, and that can overtake our goodbye.
      const auto deadline = Clock::now() + std::chrono::seconds(1);
      std::array<std::uint8_t, 4096> ignored;
      while (readable(deadline) && read_available(ignored) != std::size_t{0}) {}
    } catch (const std::exception&) {
    }
    connected_ = false;
    stream_.reset();
  }

 private:
  using Clock = std::chrono::steady_clock;

  Stream& stream() {
    if (!stream_) throw std::runtime_error("MQTT: not connected");
    return *stream_;
  }
  void require_connected() const {
    if (!connected_) throw std::runtime_error("MQTT: not connected");
  }

  void write(const Bytes& packet) {
    stream().write_all(packet);
    last_sent_ = Clock::now();
  }

  // Waits for input until the deadline. has_pending() first: see Stream.
  bool readable(Clock::time_point deadline) {
    return stream().has_pending() || detail::wait_ready(stream().fd(), POLLIN, deadline);
  }

  // Reads without waiting; nullopt = nothing there after all. A readable TLS socket does not
  // promise data for us: it may hold half a record, or a message for the TLS layer itself. A
  // blocking read would then hang, and take the event loop with it.
  std::optional<std::size_t> read_available(std::span<std::uint8_t> buffer) {
    set_nonblocking(stream().fd());
    std::optional<std::size_t> count;
    try {
      count = stream().read_some(buffer);
    } catch (const std::system_error& e) {
      if (e.code() != std::errc::resource_unavailable_try_again) throw;
    }
    detail::set_blocking(stream().fd());   // write_all() needs it
    return count;
  }

  template <class Condition>
  void wait_until(const std::string& answer, Condition done) {
    const auto deadline = Clock::now() + answer_timeout_;
    while (!done()) {
      if (!readable(deadline)) throw std::runtime_error("MQTT: broker did not send " + answer);
      process_readable();
    }
  }

  // When tick() has something to do: send the next ping, or give up on the last one.
  Clock::time_point next_tick() const {
    if (options_.keep_alive.count() == 0) return Clock::time_point::max();   // never
    const auto half = std::chrono::milliseconds(options_.keep_alive) / 2;
    return (ping_sent_ ? *ping_sent_ : std::min(last_sent_, last_received_)) + half;
  }

  // 1 to 65535, then from the start. 0 is not a valid id, and an id that still waits for its
  // answer must not be used twice.
  std::uint16_t next_packet_id() {
    for (int tries = 0; tries < 0xFFFF; ++tries) {
      if (++last_id_ == 0) ++last_id_;
      if (!unacked_.contains(last_id_) && !subscribing_.contains(last_id_)) return last_id_;
    }
    throw std::runtime_error("MQTT: too many unconfirmed messages");
  }

  void handle(const MqttPacket& packet) {
    ByteReader in(packet.body);
    if (!connected_) {
      if (packet.type != mqtt_type::Connack) throw ParseError("MQTT: expected CONNACK first");
      in.u8();   // "I still know your session": we subscribe again anyway
      check_connack(in.u8());
      connected_ = true;
      return;
    }
    switch (packet.type) {
      case mqtt_type::Publish: {
        const auto [message, id] = parse_publish(packet);
        // A copy, because the handler may replace itself with on_message().
        if (const Handler handler = on_message_) handler(message);
        // Confirm only after the handler has done its work. If we crash in between, the broker
        // sends the message again: "at least once".
        if (message.qos == 1 && connected_) write(encode_puback(id));
        break;
      }
      case mqtt_type::Puback: {
        const std::uint16_t id = in.u16();
        if (unacked_.erase(id) == 0) break;   // not ours, or confirmed twice: harmless
        if (const auto handler = on_ack_) handler(id);
        break;
      }
      case mqtt_type::Suback: {
        const auto it = subscribing_.find(in.u16());
        if (it == subscribing_.end()) throw ParseError("MQTT: SUBACK that nobody waits for");
        it->second = in.u8();
        break;
      }
      case mqtt_type::Pingresp:
        ping_sent_.reset();
        break;
      default:
        throw ParseError("MQTT: packet type that a broker must not send");
    }
  }

  static void check_connack(std::uint8_t code) {
    switch (code) {
      case 0: return;
      case 1: throw std::runtime_error("MQTT: broker does not speak version 3.1.1");
      case 2: throw std::runtime_error("MQTT: broker rejected the client id");
      case 3: throw std::runtime_error("MQTT: broker is unavailable");
      case 4: throw std::runtime_error("MQTT: bad user name or password");
      case 5: throw std::runtime_error("MQTT: not authorised");
      default: throw ParseError("MQTT: unknown CONNACK code");
    }
  }

  std::unique_ptr<Stream> stream_;   // empty after disconnect()
  MqttOptions options_;
  Handler on_message_;
  std::function<void(std::uint16_t)> on_ack_;
  MqttDecoder decoder_;
  bool connected_ = false;
  std::chrono::milliseconds answer_timeout_{};
  Clock::time_point last_sent_{};
  Clock::time_point last_received_{};
  std::optional<Clock::time_point> ping_sent_;   // set while we wait for a PINGRESP
  std::uint16_t last_id_ = 0;
  std::set<std::uint16_t> unacked_;
  std::map<std::uint16_t, std::optional<std::uint8_t>> subscribing_;   // id -> the answer
};

}  // namespace nk
