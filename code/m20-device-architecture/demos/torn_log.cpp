// A log file whose writer may die at any moment, and a reader that can tell what is left.
//   torn_log write FILE     adds records slowly, one byte at a time, until you kill it
//   torn_log read FILE      lists the good records and says how the file ends
#include <fcntl.h>
#include <unistd.h>

#include <chrono>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

using namespace std::chrono_literals;

// The CRC-32 of Ethernet, zip and PNG, one bit at a time.
std::uint32_t crc32(nk::ByteView data) {
  std::uint32_t crc = 0xFFFFFFFF;
  for (const std::uint8_t byte : data) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit) crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320 : crc >> 1;
  }
  return ~crc;
}

// [u32 length][u32 crc][bytes], big-endian
nk::Bytes encode(std::string_view text) {
  nk::ByteWriter out;
  out.u32(static_cast<std::uint32_t>(text.size())).u32(crc32(nk::as_bytes(text))).text(text);
  return out.take();
}

void write_slowly(const std::string& path) {
  // O_APPEND: every write goes to the end. Nothing that is already in the file is ever touched.
  const nk::UniqueFd fd(::open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644));
  if (!fd) nk::throw_errno("open " + path);
  for (int number = 1;; ++number) {
    for (const std::uint8_t byte : encode("reading " + std::to_string(number) + ": 21.5 C")) {
      if (::write(fd.get(), &byte, 1) != 1) nk::throw_errno("write");
      std::this_thread::sleep_for(5ms);   // gives you time to hit the middle of a record
    }
  }
}

void read_back(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) nk::throw_errno("open " + path);
  const nk::Bytes data(std::istreambuf_iterator<char>(file), {});
  nk::ByteReader in(data);
  while (in.remaining() > 0) {
    const std::size_t start = in.position();
    if (in.remaining() < 8) {
      std::cout << "torn at byte " << start << ": only " << in.remaining() << " bytes of a header\n";
      return;
    }
    const std::uint32_t length = in.u32();
    const std::uint32_t crc = in.u32();
    if (length == 0 || length > in.remaining()) {
      std::cout << "torn at byte " << start << ": header promises " << length << " bytes, "
                << in.remaining() << " are there\n";
      return;
    }
    const nk::ByteView record = in.bytes(length);
    if (crc32(record) == crc) std::cout << "ok       " << nk::to_text(record) << "\n";
    else std::cout << "damaged  " << nk::to_text(record) << "\n";
  }
  std::cout << "clean end at byte " << in.position() << "\n";
}

int main(int argc, char** argv) {
  const std::string what = argc == 3 ? argv[1] : "";
  if (what != "write" && what != "read") {
    std::cerr << "usage: torn_log write|read FILE\n";
    return 2;
  }
  try {
    what == "write" ? write_slowly(argv[2]) : read_back(argv[2]);
  } catch (const std::exception& problem) {
    std::cerr << "torn_log: " << problem.what() << "\n";
    return 1;
  }
}
