// A parser that remembers how far it got. The format is a toy: a line "SEND <count>", then
// exactly <count> bytes, then the next parcel.
//   parcels [piece-size]        default 4
#include <algorithm>
#include <charconv>
#include <cstddef>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"

class ParcelParser {
 public:
  void feed(std::string_view piece) { buffer_ += piece; }

  // The next complete parcel, or nullopt if more bytes are needed.
  std::optional<std::string> next() {
    while (true) {
      switch (state_) {
        case State::Line: {
          const std::size_t end = buffer_.find('\n');
          if (end == std::string::npos) return std::nullopt;   // not yet; try again later
          left_ = read_count(buffer_.substr(0, end));
          buffer_.erase(0, end + 1);
          state_ = State::Contents;
          break;
        }
        case State::Contents: {
          const std::size_t count = std::min(left_, buffer_.size());
          contents_.append(buffer_, 0, count);
          buffer_.erase(0, count);
          left_ -= count;
          if (left_ > 0) return std::nullopt;                  // not yet, but nothing is lost
          state_ = State::Line;
          std::string finished;
          finished.swap(contents_);                            // contents_ is empty again
          return finished;
        }
      }
    }
  }

  std::string where() const {
    if (state_ == State::Line) return "Line, holding \"" + buffer_ + "\"";
    return "Contents, " + std::to_string(left_) + " bytes to go";
  }

 private:
  enum class State { Line, Contents };

  static std::size_t read_count(const std::string& line) {
    const std::string word = "SEND ";
    std::size_t count = 0;
    const char* const end = line.data() + line.size();
    if (!line.starts_with(word)) throw nk::ParseError("expected SEND");
    const auto result = std::from_chars(line.data() + word.size(), end, count);
    if (result.ec != std::errc{} || result.ptr != end) throw nk::ParseError("bad count");
    if (count > 1000) throw nk::ParseError("parcel is too big");
    return count;
  }

  State state_ = State::Line;
  std::string buffer_;        // arrived, not used yet
  std::string contents_;      // the part of this parcel that we already have
  std::size_t left_ = 0;      // the part that is missing
};

int main(int argc, char** argv) {
  const std::string stream = "SEND 5\nhelloSEND 0\nSEND 3\nabc";
  const std::size_t step = argc > 1 ? std::max(1, std::atoi(argv[1])) : 4;
  ParcelParser parser;
  for (std::size_t at = 0; at < stream.size(); at += step) {
    const std::string piece = stream.substr(at, step);
    parser.feed(piece);
    while (const auto parcel = parser.next()) std::cout << "  parcel: \"" << *parcel << "\"\n";
    std::string printable = piece;
    std::replace(printable.begin(), printable.end(), '\n', '~');   // ~ stands for the line end
    std::string where = parser.where();
    std::cout << "after \"" << printable << "\": " << where << "\n";
  }
}
