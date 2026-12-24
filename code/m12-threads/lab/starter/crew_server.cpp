// Lab 12 — the LED server again, now with a crew: a slow client keeps one worker busy, not all.
//   lab_crew_server [port] [bind-address] [workers] [idle-seconds]
//   default:         5121   127.0.0.1      4         30
#include <chrono>
#include <cstdint>
#include <iostream>
#include <stdexcept>
#include <string>

#include "crew_session.hpp"
#include "nk/bench.hpp"
#include "nk/tcp_server.hpp"
#include "nk/thread_pool.hpp"

// Accepts clients for ever and gives each one to the pool.
void serve_forever(int listener, nk::ThreadPool& pool, Desk& desk, std::chrono::seconds idle) {
  while (true) {
    nk::Accepted client = nk::tcp_accept(listener);
    // TODO 9: submit a job that runs serve_client() for this client. std::function must be able to
    //         copy its job, and a UniqueFd cannot be copied. So let release() give you the bare
    //         number, capture that, and make a UniqueFd from it in the first line of the job.
    //         If the pool refuses the job, close the connection yourself and return.
    (void)pool, (void)desk, (void)idle;
    throw std::logic_error("TODO 9: serve_forever");
  }
}

// GIVEN. The tests read the line "Listening on ADDRESS:PORT", so do not change it.
int main(int argc, char** argv) {
  try {
    const int port = argc > 1 ? std::stoi(argv[1]) : 5121;
    const std::string bind_address = argc > 2 ? argv[2] : "127.0.0.1";
    const int workers = argc > 3 ? std::stoi(argv[3]) : 4;
    const std::chrono::seconds idle(argc > 4 ? std::stoi(argv[4]) : 30);
    if (port < 0 || port > 65535) throw std::invalid_argument("the port must be 0 to 65535");
    if (workers < 1 || workers > 64) throw std::invalid_argument("the workers must be 1 to 64");

    Desk desk(nk::open_bench());
    const nk::UniqueFd listener = nk::tcp_listen(static_cast<std::uint16_t>(port), bind_address);
    // Declared after the desk, so destroyed before it: no worker can outlive what it uses.
    nk::ThreadPool pool(static_cast<std::size_t>(workers), 8);
    if (bind_address != "127.0.0.1") {
      std::cerr << "WARNING: no password and no encryption. Anyone who can reach " << bind_address
                << " can switch these LEDs.\n";
    }
    std::cout << "Listening on " << bind_address << ":" << nk::local_port(listener.get()) << std::endl;
    serve_forever(listener.get(), pool, desk, idle);
  } catch (const std::exception& problem) {
    std::cerr << "crew_server: " << problem.what() << "\n";
    return 1;
  }
}
