#include <cstdint>
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>

#include "nk/ipv4.hpp"
#include "nktest.hpp"

using nk::Cidr;
using nk::Ipv4Addr;

// These helpers turn "parse gave nothing" into a readable failure instead of a crash.
Ipv4Addr address(const std::string& text) {
  const auto result = Ipv4Addr::parse(text);
  if (!result) throw nktest::Failure{"Ipv4Addr::parse(\"" + text + "\") returned nullopt, but this address is valid"};
  return *result;
}

Cidr subnet(const std::string& text) {
  const auto result = Cidr::parse(text);
  if (!result) throw nktest::Failure{"Cidr::parse(\"" + text + "\") returned nullopt, but this subnet is valid"};
  return *result;
}

void refuse_address(const std::string& text, const std::string& why) {
  if (Ipv4Addr::parse(text)) throw nktest::Failure{"Ipv4Addr::parse(\"" + text + "\") must be nullopt: " + why};
}

void refuse_subnet(const std::string& text, const std::string& why) {
  if (Cidr::parse(text)) throw nktest::Failure{"Cidr::parse(\"" + text + "\") must be nullopt: " + why};
}

// Takes a number that is there and small enough, so nullopt is a mistake.
std::uint32_t number_from(std::string_view& text, std::uint32_t max) {
  const std::string call = "take_number(\"" + std::string(text) + "\", max " + std::to_string(max) + ")";
  const auto number = nk::detail::take_number(text, max);
  if (!number) throw nktest::Failure{call + " returned nullopt, but there is a good number at the front"};
  return *number;
}

// Addresses and masks are easier to compare in hex: two digits are one part.
std::string hex(std::uint32_t value) {
  std::ostringstream out;
  out << "0x" << std::hex << std::setfill('0') << std::setw(8) << value;
  return out.str();
}

TEST_CASE("TODO 1: take_number uses up the digits and leaves the rest") {
  std::string_view text = "192.168";
  CHECK_EQ(number_from(text, 255), 192u);
  CHECK_EQ(text, std::string_view(".168"));

  text = "0/8";
  CHECK_EQ(number_from(text, 255), 0u);
  CHECK_EQ(text, std::string_view("/8"));
}

TEST_CASE("TODO 1: take_number refuses what is not a clean number") {
  for (std::string_view bad : {"", ".5", "-1", "+1", " 1", "x", "256", "010", "00", "4294967297",
                               "99999999999999999999"}) {
    std::string_view text = bad;
    if (nk::detail::take_number(text, 255)) {
      throw nktest::Failure{"take_number(\"" + std::string(bad) + "\", max 255) must be nullopt"};
    }
  }
}

TEST_CASE("TODO 1: take_number respects max and the end of its text") {
  std::string_view text = "32";
  CHECK_EQ(number_from(text, 32), 32u);
  text = "33";
  if (nk::detail::take_number(text, 32)) throw nktest::Failure{"take_number(\"33\", max 32) must be nullopt"};

  // A view can end in the middle of a longer text. The digits behind its end are not its own.
  text = std::string_view("1925").substr(0, 3);
  const auto number = nk::detail::take_number(text, 255);
  if (!number || *number != 192 || !text.empty()) {
    throw nktest::Failure{"the text was \"192\", cut out of \"1925\": compare with text.size() before you read a character"};
  }
}

TEST_CASE("TODO 2: parse puts the first number in the highest bits") {
  CHECK_EQ(hex(address("192.168.1.10").value), "0xc0a8010a");
  CHECK_EQ(hex(address("0.0.0.0").value), "0x00000000");
  CHECK_EQ(hex(address("255.255.255.255").value), "0xffffffff");
  CHECK(address("10.0.0.9") < address("10.0.0.10"));   // as numbers, not as text
}

TEST_CASE("TODO 2: parse refuses bad addresses") {
  refuse_address("", "it is empty");
  refuse_address("1.2.3", "a part is missing");
  refuse_address("1.2.3.", "the last part is missing");
  refuse_address(".1.2.3", "the first part is missing");
  refuse_address("1..2.3", "a part is empty");
  refuse_address("1.2.3.4.5", "there is a fifth part");
  refuse_address("1.2.3.4x", "something is left over at the end");
  refuse_address("1.2.3.4 ", "a space is left over at the end");
  refuse_address(" 1.2.3.4", "it starts with a space");
  refuse_address("1.2.3.256", "256 does not fit in 8 bits");
  refuse_address("01.2.3.4", "a leading zero is ambiguous");
  refuse_address("1.2.3.-4", "a minus sign is not a digit");
  refuse_address("1,2,3,4", "the separator is a dot");
  refuse_address("1.2.3.99999999999999999999", "the number overflows");
}

TEST_CASE("TODO 3: to_string is the reverse of parse") {
  CHECK_EQ(Ipv4Addr{0xC0A8010Au}.to_string(), "192.168.1.10");
  CHECK_EQ(Ipv4Addr{0}.to_string(), "0.0.0.0");
  CHECK_EQ(Ipv4Addr{0xFFFFFFFFu}.to_string(), "255.255.255.255");
}

TEST_CASE("TODO 4: mask, from /0 to /32") {
  CHECK_EQ(hex(Cidr{Ipv4Addr{0}, 24}.mask()), "0xffffff00");
  CHECK_EQ(hex(Cidr{Ipv4Addr{0}, 20}.mask()), "0xfffff000");
  CHECK_EQ(hex(Cidr{Ipv4Addr{0}, 1}.mask()), "0x80000000");
  CHECK_EQ(hex(Cidr{Ipv4Addr{0}, 32}.mask()), "0xffffffff");
  volatile unsigned zero = 0;   // keeps the compiler from working out the shift in advance
  CHECK_EQ(hex(Cidr{Ipv4Addr{0}, zero}.mask()), "0x00000000");
}

TEST_CASE("TODO 5: Cidr::parse switches the host bits off") {
  CHECK_EQ(subnet("192.168.1.77/24").to_string(), "192.168.1.0/24");
  CHECK_EQ(subnet("172.16.99.1/12").to_string(), "172.16.0.0/12");
  CHECK_EQ(subnet("10.0.0.1/32").to_string(), "10.0.0.1/32");
  CHECK_EQ(subnet("1.2.3.4/0").to_string(), "0.0.0.0/0");
}

TEST_CASE("TODO 5: Cidr::parse refuses bad subnets") {
  refuse_subnet("", "it is empty");
  refuse_subnet("10.0.0.0", "there is no /prefix");
  refuse_subnet("10.0.0.0/", "the prefix is empty");
  refuse_subnet("/8", "the address is empty");
  refuse_subnet("10.0.0/8", "the address has three parts");
  refuse_subnet("10.0.0.0/33", "an address has only 32 bits");
  refuse_subnet("10.0.0.0/08", "a leading zero is ambiguous");
  refuse_subnet("10.0.0.0/ 8", "a space is not a digit");
  refuse_subnet("10.0.0.0/8/8", "something is left over at the end");
  refuse_subnet("10.0.0.0/8 ", "a space is left over at the end");
  refuse_subnet("10.0.0.0/4294967304", "the prefix overflows");
}

TEST_CASE("TODO 6: contains") {
  const Cidr home = subnet("192.168.1.0/24");
  CHECK(home.contains(address("192.168.1.0")));
  CHECK(home.contains(address("192.168.1.255")));
  CHECK(!home.contains(address("192.168.2.0")));
  CHECK(!home.contains(address("192.168.0.255")));
  CHECK(subnet("0.0.0.0/0").contains(address("203.0.113.10")));
  // A Cidr built by hand can still have host bits. contains() must ignore them.
  CHECK((Cidr{address("192.168.1.77"), 24}.contains(address("192.168.1.3"))));
}

TEST_CASE("TODO 7: broadcast") {
  CHECK_EQ(subnet("192.168.1.0/24").broadcast().to_string(), "192.168.1.255");
  CHECK_EQ(subnet("10.20.16.0/20").broadcast().to_string(), "10.20.31.255");
  CHECK_EQ(subnet("10.0.0.1/32").broadcast().to_string(), "10.0.0.1");
  CHECK_EQ(subnet("0.0.0.0/0").broadcast().to_string(), "255.255.255.255");
  // Built by hand, with host bits left in the network.
  CHECK_EQ((Cidr{address("192.168.1.77"), 24}.broadcast().to_string()), "192.168.1.255");
}

TEST_CASE("TODO 8: usable_hosts") {
  CHECK_EQ(subnet("192.168.1.0/24").usable_hosts(), 254u);
  CHECK_EQ(subnet("10.0.0.0/30").usable_hosts(), 2u);
  CHECK_EQ(subnet("10.0.0.0/31").usable_hosts(), 2u);
  CHECK_EQ(subnet("10.0.0.1/32").usable_hosts(), 1u);
  CHECK_EQ(subnet("0.0.0.0/0").usable_hosts(), 4294967294u);
}

TEST_MAIN()
