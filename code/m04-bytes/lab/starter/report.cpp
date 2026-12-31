// Given, complete: uses YOUR nk/bytes.hpp to write and read a node report.
//   lab_report encode NODE NUMBER LAMPS HUNDREDTHS NAME > report.bin
//   lab_report decode < report.bin
//
// Layout, big-endian: u8 node, u16 report number, u8 status (low three bits = lamps),
//                     i16 temperature in hundredths of a degree, u8 name length in bytes, name
#include <charconv>
#include <chrono>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

#include "lamps.hpp"
#include "nk/bytes.hpp"
#include "nk/gpio.hpp"

namespace {

// Seven bytes in front of the name, and at most 255 for the name.
constexpr std::size_t largest_report = 7 + 255;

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
  if (name.size() > 255) throw std::invalid_argument("a name has at most 255 bytes");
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
  Lamps lamps(open_led(17, "red"), open_led(27, "yellow"), open_led(22, "green"));
  lamps.show(value);
  std::this_thread::sleep_for(std::chrono::seconds(3));
  lamps.off();
}

// A name from outside can hold any byte, also orders to the terminal. Show what a dump would show.
std::string printable(nk::ByteView bytes) {
  std::string text;
  for (const std::uint8_t b : bytes) text += (b >= 0x20 && b <= 0x7E) ? static_cast<char>(b) : '.';
  return text;
}

void decode() {
  // The sender does not decide how much we read. One byte more than the largest report is enough
  // to see that there is too much: then something is left over after the name.
  std::string input(largest_report + 1, '\0');
  std::cin.read(input.data(), static_cast<std::streamsize>(input.size()));
  input.resize(static_cast<std::size_t>(std::cin.gcount()));   // as many as really came
  std::cout << nk::hexdump(nk::as_bytes(input));
  nk::ByteReader reader(nk::as_bytes(input));
  const unsigned node = reader.u8();
  const unsigned report = reader.u16();
  const unsigned lamps = reader.u8() & 0x07;
  const int temperature = nk::sign_extend(reader.u16(), 16);
  const std::size_t length = reader.u8();
  const std::string name = printable(reader.bytes(length));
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
    // A stream does not complain when its text is lost. Send everything off, and then ask.
    std::cout << std::flush;
    if (!std::cout) throw std::runtime_error("cannot write to standard output");
    return 0;
  } catch (const nk::ParseError& problem) {
    std::cerr << "bad report: " << problem.what() << "\n";
  } catch (const std::exception& problem) {
    std::cerr << "error: " << problem.what() << "\n";
  }
  return 1;
}
