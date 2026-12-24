// Sends a heartbeat every second and gives up when three answers in a row are missing.
//   still_there HOST PORT
#include <sys/timerfd.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <string>

#include "nk/connection.hpp"
#include "nk/event_loop.hpp"
#include "nk/framing.hpp"
#include "nk/tcp.hpp"

using Clock = std::chrono::steady_clock;
constexpr std::chrono::milliseconds kSilenceLimit{3500};   // between the 3rd tick and the 4th

nk::UniqueFd every_second() {   // the timer from lesson 1
  nk::UniqueFd timer(::timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC));
  if (!timer) nk::throw_errno("timerfd_create");
  itimerspec setting{};
  setting.it_value.tv_sec = 1;
  setting.it_interval.tv_sec = 1;
  if (::timerfd_settime(timer.get(), 0, &setting, nullptr) < 0) nk::throw_errno("timerfd_settime");
  return timer;
}

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: still_there HOST PORT\n";
    return 2;
  }
  try {
    nk::EventLoop loop;
    nk::FrameDecoder decoder;
    auto last_heard = Clock::now();   // connecting counts as the first sign of life

    const auto peer = nk::Connection::create(
        loop, nk::tcp_connect(argv[1], static_cast<std::uint16_t>(std::stoi(argv[2]))),
        [&](nk::Connection&, nk::ByteView data) {
          decoder.feed(data);
          while (decoder.next()) last_heard = Clock::now();   // any whole message will do
        },
        [&](nk::Connection&) {
          std::cout << "connection closed" << std::endl;
          loop.stop();
        });
    std::cout << "connected" << std::endl;

    const nk::UniqueFd timer = every_second();
    loop.add(timer.get(), EPOLLIN, [&](std::uint32_t) {
      std::uint64_t expirations = 0;
      if (::read(timer.get(), &expirations, sizeof expirations) < 0) nk::throw_errno("read timer");

      const std::chrono::duration<double> silence = Clock::now() - last_heard;
      std::cout << "last sign of life " << std::fixed << std::setprecision(1) << silence.count()
                << " s ago" << std::endl;
      if (silence > kSilenceLimit) {
        std::cout << "silent for too long: ";
        return peer->close();   // calls the close handler above
      }
      peer->send(nk::encode_frame({nk::MsgType::Ping, {}}));
    });
    loop.run();
    return 1;   // the only way out is losing the peer
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 1;
  }
}
