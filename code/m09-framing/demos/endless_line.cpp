// A sender that never ends its line, and two decoders with the same limit of 4096.
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

#include "memory.hpp"
#include "nk/bytes.hpp"

// Knows only \n. Here a \r would count as text, so this is not yet the decoder of the lab.
class LineTable {
 public:
  LineTable(std::size_t max_line, bool judges_unfinished_lines)
      : max_line_(max_line), judges_unfinished_lines_(judges_unfinished_lines) {}

  void feed(std::string_view piece) { table_ += piece; }

  std::optional<std::string> next() {
    const std::size_t newline = table_.find('\n');
    const bool finished = newline != std::string::npos;
    // Without a newline, everything on the table belongs to one unfinished line.
    const std::size_t length = finished ? newline : table_.size();
    if ((finished || judges_unfinished_lines_) && length > max_line_) {
      throw nk::ParseError("line too long");
    }
    if (!finished) return std::nullopt;
    const std::string line = table_.substr(0, newline);
    table_.erase(0, newline + 1);
    return line;
  }

 private:
  std::string table_;
  std::size_t max_line_;
  bool judges_unfinished_lines_;
};

void listen_to_the_endless_line(LineTable table) {
  const std::string piece(64 * 1024, 'a');   // 64 KiB, and no newline in it
  const long before = memory_in_use();
  std::size_t arrived = 0;
  try {
    for (int number = 1; number <= 512; ++number) {
      table.feed(piece);
      arrived += piece.size();
      while (table.next()) {
      }
      if (number % 128 == 0) {
        std::cout << "  " << arrived / 1024 / 1024 << " MiB have arrived, no line yet. Memory grew by "
                  << (memory_in_use() - before) / 1024 << " MiB" << std::endl;
      }
    }
    std::cout << "  now a newline" << std::endl;
    table.feed("\n");
    table.next();
  } catch (const nk::ParseError& problem) {
    std::cout << "  refused after " << arrived / 1024 << " KiB: " << problem.what() << std::endl;
  }
}

int main() {
  std::cout << "judges a line when it is finished\n";
  listen_to_the_endless_line(LineTable(4096, false));
  std::cout << "judges unfinished lines, too\n";
  listen_to_the_endless_line(LineTable(4096, true));
}
