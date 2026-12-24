// Is this file really from the owner of the key?   signed_note PUBLIC_KEY FILE SIGNATURE
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/ota.hpp"

std::string read_file(const std::string& path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) nk::throw_errno("open " + path);
  return std::string(std::istreambuf_iterator<char>(file), {});
}

int main(int argc, char** argv) {
  if (argc != 4) {
    std::cerr << "usage: signed_note PUBLIC_KEY FILE SIGNATURE\n";
    return 2;
  }
  try {
    const std::string key = read_file(argv[1]);
    const std::string data = read_file(argv[2]);
    const std::string signature = read_file(argv[3]);
    std::cout << "SHA-256:   " << nk::sha256_hex(nk::as_bytes(data)) << "\n"
              << "signature: " << signature.size() << " bytes\n";
    const bool ours = nk::verify_ed25519(key, nk::as_bytes(data), nk::as_bytes(signature));
    std::cout << (ours ? "accepted: the owner of the key signed exactly these bytes\n"
                       : "REFUSED: these bytes were not signed with that key\n");
    return ours ? 0 : 1;
  } catch (const std::exception& problem) {
    std::cerr << problem.what() << "\n";
    return 2;
  }
}
