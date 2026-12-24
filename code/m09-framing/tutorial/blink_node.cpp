// Light patterns for the breadboard, sent over TCP in a small protocol of our own.
//
// One frame:  u8 count (1..16) | count steps
// One step:   u8 lights (bit 0 red, bit 1 yellow, bit 2 green) | u8 ticks (1..40, 50 ms each)
//
//   blink_node example          print one encoded frame
//   blink_node play             decode that frame byte by byte and play it
//   blink_node serve [address]  wait for frames on port 7010
#include <array>
#include <chrono>
#include <cstdint>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/tcp.hpp"
#include "nk/tcp_server.hpp"

// ---- step 1: the format ------------------------------------------------------------

constexpr std::size_t max_steps = 16;
constexpr std::uint8_t max_ticks = 40;   // 40 * 50 ms = 2 seconds
constexpr std::uint8_t all_lights = 0b111;

struct Step {
  std::uint8_t lights;
  std::uint8_t ticks;
};
using Pattern = std::vector<Step>;

const Pattern chase{{0b001, 4}, {0b010, 4}, {0b100, 4}, {0b111, 10}, {0b000, 2}};

// ---- step 2: encode ----------------------------------------------------------------

nk::Bytes encode_pattern(const Pattern& pattern) {
  // A wrong pattern here is our own bug, not bad input from outside.
  if (pattern.empty() || pattern.size() > max_steps) throw std::length_error("1 to 16 steps");
  nk::ByteWriter writer;
  writer.u8(static_cast<std::uint8_t>(pattern.size()));
  for (const Step& step : pattern) writer.u8(step.lights).u8(step.ticks);
  return writer.take();
}

// ---- step 3 and 4: decode, with limits ---------------------------------------------

class PatternDecoder {
 public:
  void feed(nk::ByteView data) { buffer_.insert(buffer_.end(), data.begin(), data.end()); }

  std::optional<Pattern> next() {
    if (buffer_.empty()) return std::nullopt;   // not even the count is here
    nk::ByteReader reader(buffer_);
    const std::size_t count = reader.u8();
    if (count == 0 || count > max_steps) throw nk::ParseError("count must be 1 to 16");
    if (reader.remaining() < count * 2) return std::nullopt;   // steps still on their way

    Pattern pattern;
    for (std::size_t i = 0; i < count; ++i) {
      const std::uint8_t lights = reader.u8();
      const std::uint8_t ticks = reader.u8();
      if (lights > all_lights) throw nk::ParseError("there are only three lights");
      if (ticks == 0 || ticks > max_ticks) throw nk::ParseError("ticks must be 1 to 40");
      pattern.push_back({lights, ticks});
    }
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(reader.position()));
    return pattern;
  }

 private:
  nk::Bytes buffer_;
};

// ---- step 5: the breadboard --------------------------------------------------------

void play(const Pattern& pattern, nk::Bench& bench) {
  for (const Step& step : pattern) {
    bench.red->set((step.lights & 0b001) != 0);
    bench.yellow->set((step.lights & 0b010) != 0);
    bench.green->set((step.lights & 0b100) != 0);
    std::this_thread::sleep_for(step.ticks * std::chrono::milliseconds(50));
  }
  bench.red->set(false);
  bench.yellow->set(false);
  bench.green->set(false);
}

// ---- step 6: the network -----------------------------------------------------------

void serve_client(int client, nk::Bench& bench) {
  nk::set_io_timeout(client, std::chrono::seconds(30));   // a silent client may not stay
  PatternDecoder decoder;
  std::array<std::uint8_t, 256> chunk{};
  while (true) {
    const std::size_t n = nk::recv_some(client, chunk);
    if (n == 0) return;
    std::cout << "  " << n << " bytes arrived" << std::endl;
    decoder.feed(nk::ByteView(chunk).first(n));
    while (const auto pattern = decoder.next()) {
      std::cout << "  playing " << pattern->size() << " steps" << std::endl;
      play(*pattern, bench);
    }
  }
}

void serve(const std::string& address, nk::Bench& bench) {
  const nk::UniqueFd listener = nk::tcp_listen(7010, address);
  std::cout << "waiting on " << address << " port 7010" << std::endl;
  while (true) {
    const nk::Accepted client = nk::tcp_accept(listener.get());
    std::cout << "client connected" << std::endl;
    try {
      serve_client(client.fd.get(), bench);
      std::cout << "client finished" << std::endl;
    } catch (const std::exception& problem) {
      std::cout << "client dropped: " << problem.what() << std::endl;
    }
  }
}

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "example";
  if (mode == "example") {
    std::cout << nk::hexdump(encode_pattern(chase));
    return 0;
  }
  nk::Bench bench = nk::open_bench();
  if (mode == "play") {
    PatternDecoder decoder;
    int fed = 0;
    for (const std::uint8_t byte : encode_pattern(chase)) {
      decoder.feed(nk::ByteView(&byte, 1));
      ++fed;
      if (const auto pattern = decoder.next()) {
        std::cout << "complete after " << fed << " bytes" << std::endl;
        play(*pattern, bench);
      }
    }
  } else if (mode == "serve") {
    serve(argc > 2 ? argv[2] : "127.0.0.1", bench);
  } else {
    std::cerr << "usage: blink_node example | play | serve [address]\n";
    return 2;
  }
}
