// A pocket name server for the bench. It knows one name, sentinel.home.arpa.
//   green    the last question was about our name
//   red      the last question was about a name we do not know
//   yellow   on while a question is being handled
//   button   while it is held, the server keeps silent
//
// usage: pocket_dns [BIND_ADDRESS [ANSWER_ADDRESS]]     port 5300, stop it with Ctrl-C
#include <chrono>
#include <cstdint>
#include <iostream>
#include <string>
#include <thread>  // only for std::this_thread::sleep_for

#include "nk/bench.hpp"
#include "nk/bytes.hpp"
#include "nk/ipv4.hpp"
#include "nk/udp.hpp"

using namespace std::chrono_literals;

constexpr std::uint16_t type_a = 1;

struct Question {
  std::uint16_t id;
  std::uint16_t flags;
  std::string name;
  std::uint16_t type;
  nk::Bytes raw;   // the question exactly as it arrived, to send it back
};

Question read_question(nk::ByteView message) {
  nk::ByteReader in(message);
  Question question{};
  question.id = in.u16();
  question.flags = in.u16();
  if ((question.flags & 0x8000) != 0) throw nk::ParseError("an answer, not a question");
  if (in.u16() != 1) throw nk::ParseError("not exactly one question");
  in.bytes(6);   // the other three counts

  const std::size_t start = in.position();
  while (const std::uint8_t length = in.u8()) {
    if (length > 63) throw nk::ParseError("bad label");
    if (!question.name.empty()) question.name += '.';
    for (const std::uint8_t c : in.bytes(length)) {
      question.name += c > 0x20 && c < 0x7F ? static_cast<char>(c) : '?';
    }
  }
  question.type = in.u16();
  in.u16();   // class
  const nk::ByteView raw = message.subspan(start, in.position() - start);
  question.raw.assign(raw.begin(), raw.end());
  return question;
}

nk::ByteWriter start_reply(const Question& question, std::uint16_t rcode, std::uint16_t answers) {
  // 0x8000: this is an answer. 0x0400: we are the authority for this name.
  // 0x0100 (recursion desired) is copied from the question.
  const auto flags = static_cast<std::uint16_t>(0x8400 | (question.flags & 0x0100) | rcode);
  nk::ByteWriter out;
  out.u16(question.id).u16(flags).u16(1).u16(answers).u16(0).u16(0).bytes(question.raw);
  return out;
}

int main(int argc, char** argv) {
  const std::string bind_address = argc > 1 ? argv[1] : "127.0.0.1";
  const auto answer = nk::Ipv4Addr::parse(argc > 2 ? argv[2] : "192.168.1.50");
  if (argc > 3 || !answer) {
    std::cerr << "usage: pocket_dns [BIND_ADDRESS [ANSWER_ADDRESS]]\n";
    return 2;
  }
  try {
    nk::Bench bench = nk::open_bench();
    const nk::UniqueFd socket = nk::udp_bind(5300, bind_address);
    std::cout << "answering on " << bind_address << " port 5300" << std::endl;

    while (true) {
      const auto datagram = nk::udp_receive(socket.get(), 1s);
      if (!datagram) continue;
      const std::string who = datagram->from.to_string();
      if (bench.button->pressed()) {
        std::cout << who << ": keeping silent" << std::endl;
        continue;
      }
      try {
        const Question question = read_question(datagram->data);
        std::cout << who << ": " << question.name << " type " << question.type << std::endl;
        bench.yellow->set(true);

        const bool known = question.name == "sentinel.home.arpa";
        const bool trap = question.name == "trap.home.arpa";
        nk::ByteWriter reply;
        if (known && question.type == type_a) {
          reply = start_reply(question, 0, 1);
          // One record: the name (a pointer to offset 12), type, class, TTL, length, data.
          reply.u16(0xC00C).u16(type_a).u16(1).u32(30).u16(4).u32(answer->value);
        } else if (trap) {
          reply = start_reply(question, 0, 1);
          const auto here = static_cast<std::uint16_t>(reply.size());
          reply.u16(static_cast<std::uint16_t>(0xC000 | here));   // a pointer to itself
          reply.u16(type_a).u16(1).u32(30).u16(4).u32(answer->value);
        } else {
          // 0 = "the name exists, but has nothing of this type", 3 = "there is no such name"
          reply = start_reply(question, known ? 0 : 3, 0);
        }
        nk::udp_send(socket.get(), datagram->from, reply.view());

        bench.green->set(known);
        bench.red->set(!known && !trap);
        std::this_thread::sleep_for(100ms);   // long enough for the eye
        bench.yellow->set(false);
      } catch (const nk::ParseError& error) {
        std::cout << who << ": ignored (" << error.what() << ")" << std::endl;
      }
    }
  } catch (const std::system_error& error) {
    std::cerr << "pocket_dns: " << error.what() << "\n";
    return 1;
  }
}
