#include <string>

#include "helpers.hpp"
#include "nk/event_loop.hpp"

TEST_CASE("TODO 3: remove takes a descriptor out of the loop, and twice does no harm") {
  nk::EventLoop loop;
  const nk::UniqueFd fd = ready_fd();
  loop.add(fd.get(), EPOLLIN, [](std::uint32_t) {});
  loop.remove(fd.get());
  loop.remove(fd.get());
  loop.remove(999);   // never was in the loop
  require(!loop.run_once(0ms), "the descriptor is still reported after remove(): EPOLL_CTL_DEL?");
  loop.add(fd.get(), EPOLLIN, [](std::uint32_t) {});   // may come back; EEXIST = not deleted
}

TEST_CASE("TODO 3: a handler that is destroyed may call remove for another descriptor") {
  nk::EventLoop loop;
  const nk::UniqueFd a = ready_fd(0), b = ready_fd(0);
  struct Cleanup {   // like a client object that tidies up behind itself
    nk::EventLoop& loop;
    int other;
    ~Cleanup() {
      try {
        loop.remove(other);
      } catch (const std::exception&) {   // TODO 3 is not written yet; a destructor must not throw
      }
    }
  };
  loop.add(b.get(), EPOLLIN, [](std::uint32_t) {});
  loop.add(a.get(), EPOLLIN,
           [cleanup = std::make_shared<Cleanup>(loop, b.get())](std::uint32_t) { (void)cleanup; });
  loop.remove(a.get());
  loop.add(b.get(), EPOLLIN, [](std::uint32_t) {});   // throws EEXIST if Cleanup did not run
}

TEST_CASE("TODO 4: run_once calls the handler with the events and says whether something happened") {
  nk::EventLoop loop;
  CHECK(!loop.run_once(0ms));
  const nk::UniqueFd fd = ready_fd();
  int calls = 0;
  std::uint32_t seen = 0;
  loop.add(fd.get(), EPOLLIN, [&](std::uint32_t events) {
    ++calls;
    seen = events;
  });
  require(loop.run_once(0ms), "a handler was due, so run_once() should return true");
  CHECK_EQ(seen, std::uint32_t{EPOLLIN});
  CHECK(loop.run_once(0ms));   // level-triggered: still readable, so reported again
  drain(fd.get());
  require(!loop.run_once(10ms), "nothing was ready, so run_once() should return false");
  CHECK_EQ(calls, 2);
}

TEST_CASE("TODO 4: a handler may remove itself and still use its captures") {
  nk::EventLoop loop;
  const nk::UniqueFd fd = ready_fd();
  std::string seen;
  loop.add(fd.get(), EPOLLIN, [&loop, &seen, number = fd.get(), text = std::string(100, 'x')](std::uint32_t) {
    loop.remove(number);
    seen = text;   // memory that is gone, unless run_once() holds on to this handler
  });
  CHECK(loop.run_once(0ms));
  require(seen == std::string(100, 'x'),
          "the handler was destroyed while it was running: hold a shared_ptr to it during the call");
  CHECK(!loop.run_once(0ms));
}

TEST_CASE("TODO 4: a handler may remove another one that is ready in the same turn") {
  nk::EventLoop loop;
  const nk::UniqueFd a = ready_fd(), b = ready_fd();
  int calls = 0;
  loop.add(a.get(), EPOLLIN, [&](std::uint32_t) { ++calls; loop.remove(b.get()); });
  loop.add(b.get(), EPOLLIN, [&](std::uint32_t) { ++calls; loop.remove(a.get()); });
  CHECK(loop.run_once(0ms));
  CHECK_EQ(calls, 1);
}

TEST_CASE("TODO 4: a reused descriptor number does not get the event of its predecessor") {
  nk::EventLoop loop;
  nk::UniqueFd fds[2] = {ready_fd(), ready_fd()};
  nk::UniqueFd replacement;
  int first = 0, fresh = 0;
  // Whichever handler runs first closes the other descriptor and opens a new, silent one,
  // which gets the same number.
  for (int i = 0; i < 2; ++i) {
    loop.add(fds[i].get(), EPOLLIN, [&, i](std::uint32_t) {
      ++first;
      loop.remove(fds[i].get());
      nk::UniqueFd& other = fds[1 - i];
      const int number = other.get();
      loop.remove(number);
      other.reset();
      replacement = ready_fd(0);
      CHECK_EQ(replacement.get(), number);
      loop.add(number, EPOLLIN, [&](std::uint32_t) { ++fresh; });
    });
  }
  loop.run_once(0ms);
  CHECK_EQ(first, 1);
  require(fresh == 0, "a brand-new, silent descriptor got an old event: compare the generation in the key");
}

TEST_CASE("TODO 4: run ends after stop, and can run again") {
  nk::EventLoop loop;
  const nk::UniqueFd fd = ready_fd();
  int calls = 0;
  loop.add(fd.get(), EPOLLIN, [&](std::uint32_t) {
    if (++calls % 3 == 0) loop.stop();
  });
  loop.run();
  CHECK_EQ(calls, 3);
  loop.run();
  CHECK_EQ(calls, 6);
}

TEST_MAIN()
