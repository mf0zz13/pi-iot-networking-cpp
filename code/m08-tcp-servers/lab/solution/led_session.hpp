// Lab 08: the conversation with one client of the LED command server.
// The rules of the conversation are in lab.md, "The commands".
#pragma once
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <optional>
#include <span>
#include <sstream>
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
  const std::vector<std::string> words = split_words(line);

  if (words.size() == 3 && words[0] == "led") {
    nk::OutputPin* const led = find_led(bench, words[1]);
    if (led == nullptr) return "ERR no such led";
    if (words[2] != "on" && words[2] != "off") return "ERR say on or off";
    led->set(words[2] == "on");
    return "OK " + words[1] + " " + words[2];
  }
  if (words.size() == 1 && words[0] == "status") {
    const auto state = [](const nk::OutputPin& led) { return led.get() ? "on" : "off"; };
    return std::string("OK red=") + state(*bench.red) + " yellow=" + state(*bench.yellow) +
           " green=" + state(*bench.green);
  }
  if (words.size() == 1 && words[0] == "temp") {
    try {
      const nk::Reading reading = bench.temperature->read();
      std::ostringstream reply;
      reply << "OK " << std::fixed << std::setprecision(1) << reading.value << ' ' << reading.unit;
      return reply.str();
    } catch (const std::exception&) {   // a loose wire is no reason to hang up on the client
      return "ERR sensor failed";
    }
  }
  if (words.size() == 1 && words[0] == "quit") return kGoodbye;
  return "ERR unknown command";
}

// Talks to one client until it hangs up or says quit. A client that stays silent for `idle`,
// breaks the connection or sends an endless line makes this function throw.
inline void serve_client(int fd, nk::Bench& bench, std::chrono::milliseconds idle) {
  nk::set_io_timeout(fd, idle);
  while (const std::optional<std::string> line = read_line(fd)) {
    const std::string reply = run_command(*line, bench);
    nk::send_all(fd, nk::as_bytes(reply + "\n"));
    if (reply == kGoodbye) return;
  }
}
