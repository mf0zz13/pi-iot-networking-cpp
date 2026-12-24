// M20 — Settings from a text file, so that the same program can run on every device:
//
//   # Sentinel in the greenhouse
//   broker = mqtt.example.org
//   port   = 8883          # MQTT over TLS
//
// One "key = value" per line. A # starts a comment at the start of a line or after a space, so
// "pass#word" is a value but "pass #word" is not. Mistakes in the file throw ParseError at start-up,
// where someone sees them, instead of turning into odd behaviour in the field.
#pragma once
#include <cerrno>
#include <charconv>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

#include "nk/bytes.hpp"
#include "nk/error.hpp"

namespace nk {

class Config {
 public:
  static Config load(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw_errno("open config " + path);
    return parse(std::string(std::istreambuf_iterator<char>(file), {}));
  }

  static Config parse(std::string_view text) {
    // TODO 1: Go through the text line by line and count the lines from 1. The last line may have
    //         no '\n'. For each line:
    //         a) without_comment(), then trim() (both given below). Skip the line if nothing is left.
    //         b) Split at the FIRST '='. trim() the key and the value. An empty value is allowed.
    //         c) Store them in values_ of a new Config. Return that at the end.
    //         Throw ParseError with exactly these texts (3 is the line number, port the key):
    //           config line 3: expected key = value
    //           config line 3: nothing in front of the =
    //           config line 3: 'port' is already set above
    (void)text;   // delete this line: it only silences a warning
    throw std::logic_error("TODO 1: Config::parse");
  }

  std::optional<std::string> get(const std::string& key) const {
    const auto found = values_.find(key);
    if (found == values_.end()) return std::nullopt;
    return found->second;
  }

  std::string require(const std::string& key) const {
    if (const auto value = get(key)) return *value;
    throw ParseError("config: missing required setting '" + key + "'");
  }

  std::string get_or(const std::string& key, const std::string& def) const {
    return get(key).value_or(def);
  }

  // The default is for a setting that is absent. One that is present but unreadable ("188e") is a
  // mistake, and using the default for it would hide the mistake.
  long get_int(const std::string& key, long def) const {
    // TODO 2: Return def if the key is absent. Otherwise convert with std::from_chars. The WHOLE
    //         value must be a number: "60s" and "" are mistakes. For a mistake throw ParseError:
    //           config: 'port' should be a whole number, not '60s'
    (void)key, (void)def;
    throw std::logic_error("TODO 2: Config::get_int");
  }

  bool get_bool(const std::string& key, bool def) const {
    const auto text = get(key);
    if (!text) return def;
    if (*text == "true" || *text == "yes" || *text == "on" || *text == "1") return true;
    if (*text == "false" || *text == "no" || *text == "off" || *text == "0") return false;
    throw ParseError("config: '" + key + "' should be true or false, not '" + *text + "'");
  }

 private:
  static constexpr std::string_view kSpace = " \t\r";  // \r: the file may come from Windows

  static std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(kSpace);
    if (first == std::string_view::npos) return "";
    return text.substr(first, text.find_last_not_of(kSpace) - first + 1);
  }

  static std::string_view without_comment(std::string_view line) {
    for (std::size_t i = 0; i < line.size(); ++i) {
      if (line[i] == '#' && (i == 0 || kSpace.find(line[i - 1]) != std::string_view::npos))
        return line.substr(0, i);
    }
    return line;
  }

  std::map<std::string, std::string> values_;
};

}  // namespace nk
