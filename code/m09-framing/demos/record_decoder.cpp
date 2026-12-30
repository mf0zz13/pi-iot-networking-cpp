// A streaming decoder: pieces of any size go in, whole records come out.
// Every record ends with ';'.
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

class RecordDecoder {
 public:
  // Take whatever the network has brought. Judge nothing.
  void feed(std::string_view piece) { table_ += piece; }

  // One complete record, or nullopt: "I need more".
  std::optional<std::string> next() {
    const std::size_t end = table_.find(';');
    if (end == std::string::npos) return std::nullopt;   // and everything stays on the table
    const std::string record = table_.substr(0, end);
    table_.erase(0, end + 1);   // the record and its ';'
    return record;
  }

 private:
  std::string table_;   // what has arrived and was not handed out yet
};

int main() {
  RecordDecoder decoder;
  for (const char* piece : {"re", "d on;gree", "n off;;yellow on;bl", "ink;"}) {
    std::cout << "feed [" << piece << "]\n";
    decoder.feed(piece);
    while (const auto record = decoder.next()) {
      std::cout << "    record [" << *record << "]\n";
    }
    std::cout << "    needs more\n";
  }
}
