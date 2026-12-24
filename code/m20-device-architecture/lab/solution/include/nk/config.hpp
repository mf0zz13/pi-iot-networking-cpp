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
    Config config;
    for (int number = 1; !text.empty(); ++number) {
      const auto newline = text.find('\n');
      const std::string_view line = trim(without_comment(text.substr(0, newline)));
      text = newline == std::string_view::npos ? "" : text.substr(newline + 1);
      if (line.empty()) continue;

      const std::string where = "config line " + std::to_string(number) + ": ";
      const auto equals = line.find('=');  // the first one: the value may contain more
      if (equals == std::string_view::npos) throw ParseError(where + "expected key = value");
      const std::string key(trim(line.substr(0, equals)));
      if (key.empty()) throw ParseError(where + "nothing in front of the =");
      // Which of two lines did the author mean? Asking is better than guessing.
      if (!config.values_.emplace(key, trim(line.substr(equals + 1))).second)
        throw ParseError(where + "'" + key + "' is already set above");
    }
    return config;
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
    const auto text = get(key);
    if (!text) return def;
    long value = 0;
    const char* end = text->data() + text->size();
    const auto [stopped, error] = std::from_chars(text->data(), end, value);
    if (error != std::errc{} || stopped != end)
      throw ParseError("config: '" + key + "' should be a whole number, not '" + *text + "'");
    return value;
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
