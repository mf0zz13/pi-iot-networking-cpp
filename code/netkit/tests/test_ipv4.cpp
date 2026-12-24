#include "nk/ipv4.hpp"
#include "nktest.hpp"

using nk::Cidr;
using nk::Ipv4Addr;

TEST_CASE("parse and print addresses") {
  CHECK(Ipv4Addr::parse("192.168.1.10")->value == 0xC0A8010Au);
  CHECK(Ipv4Addr::parse("0.0.0.0")->value == 0u);
  CHECK_EQ(Ipv4Addr::parse("255.255.255.255")->to_string(), "255.255.255.255");
  CHECK(*Ipv4Addr::parse("10.0.0.9") < *Ipv4Addr::parse("10.0.0.10"));
  CHECK(*Ipv4Addr::parse("10.0.0.9") == Ipv4Addr{0x0A000009});
}

TEST_CASE("refuse bad addresses") {
  for (const char* bad : {"", "1", "1.2.3", "1.2.3.4.5", "1.2.3.256", "1.2.3.4 ", " 1.2.3.4", "1..2.3", "1.2.3.",
                          ".1.2.3", "01.2.3.4", "1.2.3.-4", "+1.2.3.4", "1.2.3.4x", "0x1.2.3.4",
                          "1.2.3.99999999999999999999", "1,2,3,4"}) {
    CHECK(!Ipv4Addr::parse(bad));
  }
}

TEST_CASE("subnets") {
  const Cidr net = *Cidr::parse("192.168.1.77/24");
  CHECK_EQ(net.to_string(), "192.168.1.0/24");
  CHECK_EQ(net.mask(), 0xFFFFFF00u);
  CHECK_EQ(net.broadcast().to_string(), "192.168.1.255");
  CHECK_EQ(net.usable_hosts(), 254u);
  CHECK(net.contains(*Ipv4Addr::parse("192.168.1.255")));
  CHECK(!net.contains(*Ipv4Addr::parse("192.168.2.0")));
  CHECK_EQ(Cidr::parse("172.16.99.1/12")->to_string(), "172.16.0.0/12");
}

TEST_CASE("the extreme prefixes") {
  const Cidr all = *Cidr::parse("1.2.3.4/0");
  CHECK_EQ(all.mask(), 0u);
  CHECK_EQ(all.to_string(), "0.0.0.0/0");
  CHECK(all.contains(*Ipv4Addr::parse("255.0.0.1")));
  CHECK_EQ(all.broadcast().to_string(), "255.255.255.255");
  CHECK_EQ(all.usable_hosts(), 4294967294u);
  CHECK_EQ(Cidr::parse("10.0.0.0/30")->usable_hosts(), 2u);
  CHECK_EQ(Cidr::parse("10.0.0.0/31")->usable_hosts(), 2u);
  CHECK_EQ(Cidr::parse("10.0.0.1/32")->usable_hosts(), 1u);
  CHECK_EQ(Cidr::parse("10.0.0.1/32")->mask(), 0xFFFFFFFFu);
}

TEST_CASE("refuse bad subnets") {
  for (const char* bad : {"10.0.0.0", "10.0.0.0/", "10.0.0.0/33", "10.0.0.0/08", "10.0.0/8", "10.0.0.0/8/8",
                          "10.0.0.0/ 8", "/8", ""}) {
    CHECK(!Cidr::parse(bad));
  }
}

TEST_MAIN()
