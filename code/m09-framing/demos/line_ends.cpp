// The same command from two kinds of sender: one ends a line with \n, the other with \r\n.
#include <iostream>
#include <optional>
#include <string>
#include <string_view>

// Makes the invisible visible: a carriage return is printed as \r, a newline as \n.
std::string visible(std::string_view text) {
  std::string out;
  for (const char c : text) {
    if (c == '\r') {
      out += "\\r";
    } else if (c == '\n') {
      out += "\\n";
    } else {
      out += c;
    }
  }
  return out;
}

std::optional<std::string> take_line(std::string& table, bool knows_both_ends) {
  const std::size_t newline = table.find('\n');
  if (newline == std::string::npos) return std::nullopt;
  std::string_view line = std::string_view(table).substr(0, newline);
  if (knows_both_ends && line.ends_with('\r')) line.remove_suffix(1);
  const std::string result(line);   // a copy, because the next statement changes the table
  table.erase(0, newline + 1);
  return result;
}

void read_everything(bool knows_both_ends) {
  std::string table;
  for (const char* piece : {"red on\n", "red on\r", "\n", "\r\n", "red\ron\r\n", "red on\r\r\n"}) {
    table += piece;
    std::cout << "  feed " << visible(piece) << "\n";
    while (const auto line = take_line(table, knows_both_ends)) {
      std::cout << "      line [" << visible(*line) << "] "
                << (*line == "red on" ? "obeyed" : "unknown command") << "\n";
    }
  }
}

int main() {
  std::cout << "cuts at \\n and knows nothing else\n";
  read_everything(false);
  std::cout << "takes one \\r away as well\n";
  read_everything(true);
}
