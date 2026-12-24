// Tests for lab/…/include/nk/address.hpp (TODO 1 to 4). No network needed.
#include "nk/address.hpp"

#include "peer.hpp"

static nk::SocketAddress ipv4(const char* text, std::uint16_t port) {
  sockaddr_in in{};
  in.sin_family = AF_INET;
  in.sin_port = htons(port);
  ::inet_pton(AF_INET, text, &in.sin_addr);
  nk::SocketAddress address;
  std::memcpy(&address.storage, &in, sizeof in);
  address.length = sizeof in;
  return address;
}

static nk::SocketAddress ipv6(const char* text, std::uint16_t port) {
  sockaddr_in6 in{};
  in.sin6_family = AF_INET6;
  in.sin6_port = htons(port);
  ::inet_pton(AF_INET6, text, &in.sin6_addr);
  nk::SocketAddress address;
  std::memcpy(&address.storage, &in, sizeof in);
  address.length = sizeof in;
  return address;
}

TEST_CASE("TODO 1: port() of an IPv4 address (34835 instead of 5000 means: byte order)") {
  CHECK_EQ(ipv4("192.168.1.20", 5000).port(), 5000);
  CHECK_EQ(ipv4("192.168.1.20", 80).port(), 80);
}

TEST_CASE("TODO 1: port() of an IPv6 address, and 0 for an empty one") {
  CHECK_EQ(ipv6("::1", 5000).port(), 5000);
  CHECK_EQ(nk::SocketAddress{}.port(), 0);
}

TEST_CASE("TODO 2: to_string() of an IPv4 address is IP:PORT") {
  CHECK_EQ(ipv4("192.168.1.20", 5000).to_string(), "192.168.1.20:5000");
}

TEST_CASE("TODO 2: to_string() of an IPv6 address has brackets: [IP]:PORT") {
  CHECK_EQ(ipv6("2001:db8::7", 443).to_string(), "[2001:db8::7]:443");
}

TEST_CASE("TODO 2: to_string() of an empty address is (unknown address)") {
  CHECK_EQ(nk::SocketAddress{}.to_string(), "(unknown address)");
}

TEST_CASE("TODO 3+4: resolve() of a numeric IPv4 address gives exactly that address") {
  const auto found = nk::resolve("127.0.0.1", 5000, SOCK_STREAM);
  CHECK_EQ(found.size(), 1u);
  CHECK_EQ(found[0].family(), AF_INET);
  CHECK_EQ(found[0].length, static_cast<socklen_t>(sizeof(sockaddr_in)));
  CHECK_EQ(found[0].to_string(), "127.0.0.1:5000");
}

TEST_CASE("TODO 3+4: resolve() of a numeric IPv6 address (is ai_family AF_UNSPEC?)") {
  const auto found = nk::resolve("2001:db8::7", 443, SOCK_STREAM);
  CHECK_EQ(found.size(), 1u);
  CHECK_EQ(found[0].family(), AF_INET6);
  CHECK_EQ(found[0].length, static_cast<socklen_t>(sizeof(sockaddr_in6)));
  CHECK_EQ(found[0].to_string(), "[2001:db8::7]:443");
}

TEST_CASE("TODO 3: resolve() passes socktype on: each address once, not once per protocol") {
  CHECK_EQ(nk::resolve("127.0.0.1", 53, SOCK_DGRAM).size(), 1u);
}

TEST_CASE("TODO 3+4: resolve() of a name keeps every address, in the order of getaddrinfo") {
  addrinfo hints{};
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  addrinfo* list = nullptr;
  CHECK_EQ(::getaddrinfo("localhost", "5000", &hints, &list), 0);
  std::vector<std::string> expected;
  for (const addrinfo* e = list; e != nullptr; e = e->ai_next) {
    expected.emplace_back(reinterpret_cast<const char*>(e->ai_addr), e->ai_addrlen);
  }
  ::freeaddrinfo(list);

  const auto found = nk::resolve("localhost", 5000, SOCK_STREAM);
  CHECK_EQ(found.size(), expected.size());
  for (std::size_t i = 0; i < found.size(); ++i) {
    const std::string bytes(reinterpret_cast<const char*>(found[i].data()), found[i].length);
    if (bytes != expected[i]) {
      throw nktest::Failure{"address " + std::to_string(i + 1) + " of localhost is " +
                            found[i].to_string() + ", which is not what getaddrinfo said"};
    }
  }
}

TEST_CASE("TODO 3: a name that cannot exist: \"resolve NAME: REASON\", REASON from gai_strerror") {
  // Between two dots at most 63 letters are allowed, so no DNS server is ever asked.
  const std::string name(64, 'x');
  addrinfo* unused = nullptr;
  const int code = ::getaddrinfo(name.c_str(), "80", nullptr, &unused);
  CHECK(code != 0);
  std::string message;
  try {
    nk::resolve(name, 80, SOCK_STREAM);
  } catch (const std::logic_error&) {
    throw;   // a TODO that is still open
  } catch (const std::exception& e) {
    message = e.what();
  }
  if (message.empty()) throw nktest::Failure{"resolve() did not throw"};
  const std::string reason = code == EAI_SYSTEM ? std::strerror(errno) : ::gai_strerror(code);
  if (message != "resolve " + name + ": " + reason) {
    throw nktest::Failure{"the message ends in \"" + message.substr(message.rfind(':') + 1) +
                          "\", expected \"resolve NAME: " + reason + "\""};
  }
}

TEST_MAIN()
