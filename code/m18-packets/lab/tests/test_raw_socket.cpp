// Works with and without privileges: opening a packet socket may be refused, but then the
// refusal must arrive as an exception with the right reason.
#include <nktest.hpp>

#include "nk/raw_socket.hpp"

TEST_CASE("TODO 9: packet_socket names an interface that does not exist") {
  try {
    nk::packet_socket("no-such-if");
  } catch (const std::system_error& problem) {
    CHECK_EQ(problem.code().value(), ENODEV);
    CHECK(std::string(problem.what()).find("no-such-if") != std::string::npos);
    return;
  }
  throw nktest::Failure{"expected a system_error (ENODEV), and nothing was thrown"};
}

TEST_CASE("TODO 9: packet_socket on lo is bound to lo, or says that permission is missing") {
  try {
    const nk::UniqueFd fd = nk::packet_socket("lo");
    sockaddr_ll where{};
    socklen_t length = sizeof where;
    CHECK_EQ(::getsockname(fd.get(), reinterpret_cast<sockaddr*>(&where), &length), 0);
    CHECK_EQ(where.sll_ifindex, static_cast<int>(::if_nametoindex("lo")));
    CHECK_EQ(ntohs(where.sll_protocol), ETH_P_ALL);
  } catch (const std::system_error& problem) {
    CHECK_EQ(problem.code().value(), EPERM);
  }
}

TEST_MAIN()
