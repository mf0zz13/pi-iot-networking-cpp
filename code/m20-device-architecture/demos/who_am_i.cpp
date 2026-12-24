// Which device am I? The settings file may say so. If it does not, use the number inside the chip.
//   who_am_i SETTINGS_FILE [SERIAL_FILE]
#include <algorithm>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

struct Setting {
  std::string key, value;
};

// Cuts spaces off both ends. \r is there because the file may come from a Windows editor.
std::string_view trim(std::string_view text) {
  constexpr std::string_view space = " \t\r";
  const auto first = text.find_first_not_of(space);
  if (first == std::string_view::npos) return "";
  return text.substr(first, text.find_last_not_of(space) - first + 1);
}

// "device_id = sentinel-01" → {"device_id", "sentinel-01"}; nullopt if there is no '='.
std::optional<Setting> split_setting(std::string_view line) {
  const auto equals = line.find('=');   // the first one: the value may contain more of them
  if (equals == std::string_view::npos) return std::nullopt;
  return Setting{std::string(trim(line.substr(0, equals))), std::string(trim(line.substr(equals + 1)))};
}

// The rule from module 17: 1 to 32 characters, a-z, 0-9 and '-'.
bool valid_device_id(std::string_view id) {
  const auto allowed = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-'; };
  return !id.empty() && id.size() <= 32 && std::all_of(id.begin(), id.end(), allowed);
}

std::string id_from_serial(const std::string& path) {
  std::ifstream file(path);
  std::string serial;
  std::getline(file, serial, '\0');   // the kernel ends this text with a zero byte
  serial = trim(serial.substr(0, serial.find('\n')));
  if (serial.size() < 8) throw std::runtime_error("no serial number in " + path + ": set device_id");
  return "pi-" + serial.substr(serial.size() - 8);
}

int main(int argc, char** argv) {
  if (argc < 2 || argc > 3) {
    std::cerr << "usage: who_am_i SETTINGS_FILE [SERIAL_FILE]\n";
    return 2;
  }
  try {
    std::ifstream file(argv[1]);
    if (!file) throw std::runtime_error(std::string("cannot open ") + argv[1]);
    std::string id;
    for (std::string line; std::getline(file, line);) {
      const auto setting = split_setting(line);
      if (!setting) continue;
      std::cout << '[' << setting->key << "] = [" << setting->value << "]\n";
      if (setting->key == "device_id") id = setting->value;
    }
    const bool named = !id.empty();
    if (!named) id = id_from_serial(argc == 3 ? argv[2] : "/proc/device-tree/serial-number");
    if (!valid_device_id(id)) throw std::runtime_error("device id '" + id + "' is not usable in a topic");
    std::cout << "I am " << id << (named ? " (from the settings)\n" : " (from the chip)\n")
              << "I report to sentinel/" << id << "/telemetry\n";
  } catch (const std::exception& problem) {
    std::cerr << "who_am_i: " << problem.what() << "\n";
    return 1;
  }
}
