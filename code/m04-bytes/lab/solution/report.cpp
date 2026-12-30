// Given, complete: uses YOUR nk/bytes.hpp to write and read a node report.
//   lab_report encode NODE NUMBER LAMPS HUNDREDTHS NAME > report.bin
//   lab_report decode < report.bin
//
// Layout, big-endian: u8 node, u16 report number, u8 status (low three bits = lamps),
//                     i16 temperature in hundredths of a degree, u8 name length, name
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

#include "nk/bytes.hpp"
#include "nk/gpio.hpp"

namespace {

// The whole text must be one number from low to high. Without this check, node 300 would be
// cut down to one byte, and arrive as node 44.
int number(std::string_view text, int low, int high) {
  int value = 0;
  const char* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end || value < low || value > high) {
    throw std::invalid_argument("'" + std::string(text) + "' is not a number from " +
                                std::to_string(low) + " to " + std::to_string(high));
  }
  return value;
}

// Prints its result as raw bytes, so send it to a file and not to the terminal.
void encode(char** argv) {
  const std::string name = argv[6];
  if (name.size() > 255) throw std::invalid_argument("a name has at most 255 characters");
  nk::ByteWriter message;
  message.u8(static_cast<std::uint8_t>(number(argv[2], 0, 255)))
      .u16(static_cast<std::uint16_t>(number(argv[3], 0, 65535)))
      .u8(static_cast<std::uint8_t>(number(argv[4], 0, 7)))
      .u16(static_cast<std::uint16_t>(number(argv[5], -32768, 32767)))
      .u8(static_cast<std::uint8_t>(name.size()))
      .text(name);
  std::cout << nk::to_text(message.view());
}

std::unique_ptr<nk::OutputPin> open_led(unsigned line, const std::string& name) {
  const char* sim = std::getenv("NK_SIM");
  if (sim != nullptr && std::string_view(sim) == "1") {
    return std::make_unique<nk::FakeOutput>(name, true);
  }
  return std::make_unique<nk::GpioOutput>(line);
}

void show_lamps(unsigned value) {
  const auto red = open_led(17, "red");
  const auto yellow = open_led(27, "yellow");
  const auto green = open_led(22, "green");
  red->set((value & 4) != 0);
  yellow->set((value & 2) != 0);
  green->set((value & 1) != 0);
  std::this_thread::sleep_for(std::chrono::seconds(3));
  red->set(false);
  yellow->set(false);
  green->set(false);
}

void decode() {
  // Everything on standard input, up to the end of the file.
  const std::string input{std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>()};
  std::cout << nk::hexdump(nk::as_bytes(input));
  nk::ByteReader reader(nk::as_bytes(input));
  const unsigned node = reader.u8();
  const unsigned report = reader.u16();
  const unsigned lamps = reader.u8() & 0x07;
  const int temperature = nk::sign_extend(reader.u16(), 16);
  const std::size_t length = reader.u8();
  const std::string name = nk::to_text(reader.bytes(length));
  if (reader.remaining() != 0) throw nk::ParseError("bytes left over after the name");
  std::cout << "node " << node << " (" << name << "), report " << report << ", lamps " << lamps
            << ", " << std::fixed << std::setprecision(2) << temperature / 100.0 << " C\n";
  show_lamps(lamps);
}

}  // namespace

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  try {
    if (mode == "encode" && argc == 7) {
      encode(argv);
    } else if (mode == "decode" && argc == 2) {
      decode();
    } else {
      std::cerr << "usage: lab_report encode NODE NUMBER LAMPS HUNDREDTHS NAME\n"
                << "       lab_report decode\n";
      return 2;
    }
    return 0;
  } catch (const nk::ParseError& problem) {
    std::cerr << "bad report: " << problem.what() << "\n";
  } catch (const std::exception& problem) {
    std::cerr << "error: " << problem.what() << "\n";
  }
  return 1;
}
