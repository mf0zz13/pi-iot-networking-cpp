// A streaming decoder: pieces go in, whole records come out.
// Every record ends with ';'.
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"

class RecordDecoder {
 public:
  explicit RecordDecoder(std::size_t max_record) : max_record_(max_record) {}

  // Take whatever the network delivered. Decide nothing yet.
  void feed(std::string_view piece) { buffer_ += piece; }

  // One complete record, or nullopt: "I need more data".
  std::optional<std::string> next() {
    const std::size_t end = buffer_.find(';');
    // With no ';' yet, everything that waits belongs to one unfinished record.
    const std::size_t length = end == std::string::npos ? buffer_.size() : end;
    if (length > max_record_) throw nk::ParseError("record too long");
    if (end == std::string::npos) return std::nullopt;

    std::string record = buffer_.substr(0, end);
    buffer_.erase(0, end + 1);   // the record and its ';'
    return record;
  }

 private:
  std::string buffer_;
  std::size_t max_record_;
};

int main() {
  RecordDecoder decoder(12);
  for (const char* piece : {"re", "d on;gree", "n off;;yellow on;bl", "ink and never stop"}) {
    std::cout << "feed [" << piece << "]\n";
    decoder.feed(piece);
    try {
      while (const auto record = decoder.next()) {
        std::cout << "    record [" << *record << "]\n";
      }
      std::cout << "    needs more data\n";
    } catch (const nk::ParseError& problem) {
      std::cout << "    refused: " << problem.what() << "\n";
    }
  }
}
