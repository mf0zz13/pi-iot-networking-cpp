// Lab 08: the conversation with one client of the LED command server.
// The rules of the conversation are in lab.md, "The commands".
#pragma once
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/tcp.hpp"

inline constexpr std::size_t kMaxLine = 128;
inline const std::string kGoodbye = "OK bye";

// GIVEN. Reads up to the next '\n' and returns the text before it, without a final '\r'.
// At most kMaxLine bytes may stand before the '\n'. A '\r' is one of them.
// nullopt = the client hung up. A last line without '\n' is thrown away: it may be half a command.
// One byte per system call is slow but simple. Module 09 replaces it with something better.
inline std::optional<std::string> read_line(int fd) {
  std::string line;
  while (true) {
    std::uint8_t byte = 0;
    if (nk::recv_some(fd, std::span(&byte, 1)) == 0) return std::nullopt;
    if (byte == '\n') {
      if (!line.empty() && line.back() == '\r') line.pop_back();
      return line;
    }
    // Without a limit, a client that never sends '\n' could fill the Pi's memory.
    if (line.size() == kMaxLine) throw nk::ParseError("line too long");
    line += static_cast<char>(byte);
  }
}

// GIVEN. "led  red on" → {"led", "red", "on"}
inline std::vector<std::string> split_words(const std::string& line) {
  std::istringstream input(line);
  std::vector<std::string> words;
  for (std::string word; input >> word;) words.push_back(word);
  return words;
}

// GIVEN. The pin for a colour, or nullptr if there is no such LED.
inline nk::OutputPin* find_led(nk::Bench& bench, const std::string& colour) {
  if (colour == "red") return bench.red.get();
  if (colour == "yellow") return bench.yellow.get();
  if (colour == "green") return bench.green.get();
  return nullptr;
}

// Carries out one command and returns the reply, without a line ending.
inline std::string run_command(const std::string& line, nk::Bench& bench) {
  // TODO 5: follow the table in lab.md: led, status, temp, quit, and an ERR for all the rest.
  //         split_words() and find_led() do the tedious parts. For quit, return kGoodbye.
  (void)bench;   // delete this line
  throw std::logic_error("TODO 5: run_command \"" + line + "\"");
}

// Talks to one client until it hangs up or says quit. A client that stays silent for `idle`,
// breaks the connection or sends an endless line makes this function throw.
inline void serve_client(int fd, nk::Bench& bench, std::chrono::milliseconds idle) {
  // TODO 6: set the timeout. Then, for every line: run the command and send the reply plus "\n".
  //         Return when read_line() gives nullopt, or after you have sent kGoodbye.
  //         Catch nothing here: the caller has to know that this client went wrong.
  (void)fd;      // delete these three lines
  (void)bench;
  (void)idle;
  throw std::logic_error("TODO 6: serve_client");
}
