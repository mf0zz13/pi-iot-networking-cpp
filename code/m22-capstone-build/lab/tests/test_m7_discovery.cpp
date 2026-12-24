// Milestone 7: nobody has to know the address of the device.
#include "discovery.hpp"
#include "rig.hpp"

using namespace rig;

namespace {
nk::SocketAddress at(std::uint16_t port) { return nk::resolve("127.0.0.1", port, SOCK_DGRAM).front(); }
}  // namespace

TEST_CASE("a question gets an answer: name, id, and the port of the status page") {
  Sentinel::milestone = '7';
  const TempDir dir;
  Sentinel sentinel(dir, settings(dir, unused_port()));
  const std::uint16_t port = sentinel.discovery_port();
  const nk::UniqueFd fd = nk::udp_socket();
  // Rubbish first. The device must neither answer it nor stop because of it.
  nk::udp_send(fd.get(), at(port), nk::as_bytes("who are you?"));
  nk::udp_send(fd.get(), at(port), {});
  nk::udp_send(fd.get(), at(port), encode_discovery({DiscoveryKind::Question, 0xCAFE}));

  std::optional<nk::Datagram> datagram;
  const auto deadline = Clock::now() + kPatience;
  while (!(datagram = nk::udp_receive(fd.get(), 200ms))) {
    sentinel.check_todo();
    if (Clock::now() > deadline) sentinel.complain("no answer to a question on the discovery port");
  }
  const DiscoveryMessage answer = parse_discovery(datagram->data);
  require(answer.kind == DiscoveryKind::Answer, "a question should get an Answer");
  CHECK_EQ(answer.id, 0xCAFEu);
  CHECK_EQ(answer.name, "bench-7");
  CHECK_EQ(answer.service_port, sentinel.page_port());
  require(!nk::udp_receive(fd.get(), 300ms), "one question, one answer. Rubbish gets none.");

  // The same question to the whole group. There is no broker in this test, and it must work all the same.
  nk::join_multicast(fd.get(), discovery_group, "127.0.0.1");   // so that it leaves through loopback
  nk::udp_send(fd.get(), nk::resolve(discovery_group, port, SOCK_DGRAM).front(),
               encode_discovery({DiscoveryKind::Question, 0xBEEF}));
  datagram = nk::udp_receive(fd.get(), 5s);
  if (!datagram) sentinel.complain("no answer to a question that went to the group 239.255.42.42");
  CHECK_EQ(parse_discovery(datagram->data).id, 0xBEEFu);
}

TEST_CASE("the button announces the device: three copies with one id, and nobody has to wait") {
  const TempDir dir;
  // Everybody on this machine who listens on 7012 needs that port alone, so we may have to queue.
  nk::UniqueFd ear;
  for (const auto deadline = Clock::now() + kPatience; !ear;) {
    try {
      ear = nk::udp_bind(announcement_port, "0.0.0.0");
    } catch (const std::system_error&) {
      if (Clock::now() > deadline) throw nktest::Failure{"another program uses UDP port 7012. Is lab_finder listening?"};
      ::poll(nullptr, 0, 100);
    }
  }
  nk::join_multicast(ear.get(), discovery_group, "127.0.0.1");

  Pairs pairs = settings(dir, unused_port());
  pairs["device_id"] = "bench-" + std::to_string(::getpid());   // other tests may be running too
  Sentinel sentinel(dir, pairs);
  const std::uint16_t page = sentinel.page_port();
  sentinel.signal(SIGUSR1);
  sentinel.logged("button: temperature");

  std::vector<DiscoveryMessage> copies;
  const auto deadline = Clock::now() + kPatience;
  while (copies.size() < 3) {
    sentinel.check_todo();
    if (Clock::now() > deadline) {
      sentinel.complain("the button should send 3 announcements to the group; " + std::to_string(copies.size()) + " arrived");
    }
    const auto datagram = nk::udp_receive(ear.get(), 200ms);
    if (!datagram) continue;
    try {
      const DiscoveryMessage message = parse_discovery(datagram->data);
      if (message.name == pairs["device_id"]) copies.push_back(message);
    } catch (const nk::ParseError&) {   // not ours
    }
  }
  for (const DiscoveryMessage& copy : copies) {
    require(copy.kind == DiscoveryKind::Announcement, "the button sends Announcements");
    require(copy.id == copies[0].id, "the three copies must have the same id, or a listener counts three events");
    CHECK_EQ(copy.service_port, page);
  }
  while (const auto extra = nk::udp_receive(ear.get(), 300ms)) {
    if (extra->data == encode_discovery(copies[0])) throw nktest::Failure{"more than 3 copies. Disarm the timer after the last one."};
  }
}

TEST_MAIN()
