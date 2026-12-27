// A question and its answer over UDP, with a time limit, repeats and a number on each question.
//   ask_again serve PORT                   the thermometer (uses the breadboard's sensor)
//   ask_again ask ADDRESS PORT COUNT       asks COUNT questions
// Question: u32 id.   Answer: u32 id | i32 thousandths of a degree.
#include <poll.h>
#include <sys/socket.h>

#include <chrono>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <optional>
#include <string>

#include "nk/address.hpp"
#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

constexpr int max_tries = 4;
constexpr milliseconds patience{200};

nk::UniqueFd open_socket() {
  nk::UniqueFd fd(::socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0));
  if (!fd) nk::throw_errno("socket");
  return fd;
}

void send(int fd, const nk::SocketAddress& to, nk::ByteView data) {
  const std::string what = "send to " + to.to_string();
  if (::sendto(fd, data.data(), data.size(), 0, to.data(), to.length) < 0) nk::throw_errno(what);
}

void serve(std::uint16_t port) {
  nk::Bench bench = nk::open_bench();
  const nk::UniqueFd fd = open_socket();
  const nk::SocketAddress own = nk::resolve("127.0.0.1", port, SOCK_DGRAM).front();
  const std::string what = "bind " + own.to_string();   // before the call: it may change errno
  if (::bind(fd.get(), own.data(), own.length) < 0) nk::throw_errno(what);
  std::cout << "thermometer on " << own.to_string() << std::endl;
  while (true) {
    std::uint8_t question[5];   // one byte more than a question, so that a longer datagram shows
    nk::SocketAddress from;
    from.length = sizeof from.storage;
    const ssize_t n = ::recvfrom(fd.get(), question, sizeof question, 0,
                                 reinterpret_cast<sockaddr*>(&from.storage), &from.length);
    if (n < 0) nk::throw_errno("recvfrom");
    if (n != 4) continue;   // not a question: say nothing
    const std::uint32_t id = nk::ByteReader(nk::ByteView(question, 4)).u32();
    const auto thousandths = static_cast<std::int32_t>(std::lround(bench.temperature->read().value * 1000));
    std::cout << "question " << id << std::endl;
    send(fd.get(), from,
         nk::ByteWriter().u32(id).u32(static_cast<std::uint32_t>(thousandths)).view());
  }
}

// Waits for the answer to question `id`, at most until `deadline`.
std::optional<double> wait_for_answer(int fd, std::uint32_t id, Clock::time_point deadline) {
  while (true) {
    // Calculate the rest of the time again in every round. A wrong answer must not buy more time.
    const auto left = std::chrono::ceil<milliseconds>(deadline - Clock::now());
    if (left.count() <= 0) return std::nullopt;
    pollfd waiter{fd, POLLIN, 0};
    const int ready = ::poll(&waiter, 1, static_cast<int>(left.count()));
    if (ready < 0) nk::throw_errno("poll");
    if (ready == 0) return std::nullopt;

    std::uint8_t answer[9];   // one byte more, for the same reason
    const ssize_t n = ::recvfrom(fd, answer, sizeof answer, 0, nullptr, nullptr);
    if (n < 0) nk::throw_errno("recvfrom");
    if (n != 8) continue;
    nk::ByteReader reader(nk::ByteView(answer, 8));
    const std::uint32_t answered = reader.u32();
    if (answered == id) return nk::sign_extend(reader.u32(), 32) / 1000.0;
    std::cout << "  (ignored a late answer to question " << answered << ")\n";
  }
}

void ask(const nk::SocketAddress& to, std::uint32_t count) {
  const nk::UniqueFd fd = open_socket();
  for (std::uint32_t id = 1; id <= count; ++id) {
    std::optional<double> answer;
    int tries = 0;
    while (!answer && tries < max_tries) {
      ++tries;
      send(fd.get(), to, nk::ByteWriter().u32(id).view());
      answer = wait_for_answer(fd.get(), id, Clock::now() + patience);
    }
    std::cout << "question " << id << ": ";
    if (answer) std::cout << *answer << " C after " << tries << (tries == 1 ? " try\n" : " tries\n");
    else std::cout << "gave up after " << tries << " tries\n";
  }
}

int main(int argc, char** argv) {
  const std::string mode = argc > 1 ? argv[1] : "";
  try {
    if (mode == "serve" && argc == 3) {
      serve(static_cast<std::uint16_t>(std::stoi(argv[2])));
    } else if (mode == "ask" && argc == 5) {
      ask(nk::resolve(argv[2], static_cast<std::uint16_t>(std::stoi(argv[3])), SOCK_DGRAM).front(),
          static_cast<std::uint32_t>(std::stoul(argv[4])));
    } else {
      std::cerr << "usage: ask_again serve PORT | ask ADDRESS PORT COUNT\n";
      return 2;
    }
  } catch (const std::exception& problem) {
    std::cerr << "ask_again: " << problem.what() << "\n";
    return 1;
  }
}
