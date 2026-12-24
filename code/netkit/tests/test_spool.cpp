#include <nktest.hpp>
#include <signal.h>
#include <sys/resource.h>

#include <fstream>
#include <iterator>

#include "nk/spool.hpp"

using namespace nk;
namespace fs = std::filesystem;

namespace {
// Unwraps a result that must be there. Returns a copy, because CHECK_EQ keeps only a reference and
// *f() would refer into an optional that is already gone.
template <class T> T got(const std::optional<T>& result) { return result.value(); }

// A fresh directory for each test.
struct TempDir {
  fs::path path;
  TempDir() {
    char name[] = "/tmp/nk_spool_XXXXXX";
    if (::mkdtemp(name) == nullptr) throw_errno("mkdtemp");
    path = name;
  }
  ~TempDir() { fs::remove_all(path); }
  std::string file() const { return (path / "spool.dat").string(); }
};

std::string read_all(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), {}};
}
void write_all(const std::string& path, const std::string& data) {
  std::ofstream(path, std::ios::binary | std::ios::trunc) << data;
}
// Everything a spool holds, as "a,b,c". Works on a throwaway copy so that it changes nothing.
std::string restart(const std::string& path, std::size_t max = 100) {
  const std::string copy = path + ".copy";
  fs::copy_file(path, copy, fs::copy_options::overwrite_existing);
  std::string all;
  for (Spool s(copy, max); s.size() > 0; s.pop_front()) all += (all.empty() ? "" : ",") + *s.front();
  return all;
}
}  // namespace

TEST_CASE("crc32 known values") {
  CHECK_EQ(crc32(as_bytes("123456789")), 0xCBF43926u);
  CHECK_EQ(crc32({}), 0u);
}

TEST_CASE("first in, first out, and back after a restart") {
  TempDir dir;
  Spool s(dir.file(), 10);
  CHECK_EQ(s.size(), 0u);
  CHECK(!s.front());
  s.pop_front();  // harmless
  s.append("one");
  s.append(std::string("t\0w\no", 5));
  s.append("three");
  CHECK_EQ(s.size(), 3u);
  CHECK_EQ(got(s.front()), "one");
  CHECK_EQ(restart(dir.file()), std::string("one,t\0w\no,three", 15));
  s.pop_front();
  CHECK_EQ(got(s.front()), std::string("t\0w\no", 5));
}

TEST_CASE("the file format is [length][crc][bytes], big-endian") {
  TempDir dir;
  Spool s(dir.file(), 10);
  s.append("123456789");
  CHECK_EQ(read_all(dir.file()), std::string("\0\0\0\x09\xCB\xF4\x39\x26" "123456789", 17));
}

TEST_CASE("an emptied spool empties its file") {
  TempDir dir;
  Spool s(dir.file(), 10);
  s.append("a");
  s.pop_front();
  CHECK_EQ(fs::file_size(dir.file()), 0u);
  s.append("b");
  CHECK_EQ(restart(dir.file()), "b");
}

TEST_CASE("full: the oldest goes, and the file stays bounded") {
  TempDir dir;
  Spool s(dir.file(), 3);
  std::uintmax_t largest = 0;
  for (int i = 10; i < 99; ++i) {
    s.append(std::to_string(i));
    largest = std::max(largest, fs::file_size(dir.file()));
    CHECK_EQ(restart(dir.file(), 3), s.size() == 3 ? std::to_string(i - 2) + "," + std::to_string(i - 1) + "," + std::to_string(i)
                                                   : i == 10 ? "10" : "10,11");
  }
  CHECK_EQ(s.size(), 3u);
  CHECK_EQ(s.dropped(), 86u);
  CHECK_EQ(got(s.front()), "96");
  CHECK_EQ(largest, 6u * 10);  // 2 * max_records, 10 bytes each
}

TEST_CASE("max_records 1 works, 0 is refused") {
  TempDir dir;
  Spool s(dir.file(), 1);
  s.append("a"); s.append("b"); s.append("c");
  CHECK_EQ(got(s.front()), "c");
  CHECK_EQ(s.dropped(), 2u);
  CHECK_EQ(restart(dir.file(), 1), "c");
  CHECK_THROWS(Spool(dir.file(), 0), std::invalid_argument);
}

TEST_CASE("sync: popped records do not come back") {
  TempDir dir;
  Spool s(dir.file(), 10);
  for (const char* r : {"a", "b", "c", "d"}) s.append(r);
  s.pop_front();
  CHECK_EQ(restart(dir.file()), "a,b,c,d");  // not synced: sent twice, never lost
  s.sync();
  CHECK_EQ(restart(dir.file()), "b,c,d");
  CHECK(!fs::exists(dir.file() + ".tmp"));
  s.append("e");  // goes to the new file, not to the replaced one
  CHECK_EQ(restart(dir.file()), "b,c,d,e");
  s.sync();
  CHECK_EQ(restart(dir.file()), "b,c,d,e");
}

TEST_CASE("sync does not rewrite the file when only dropped records are in the way") {
  TempDir dir;
  Spool s(dir.file(), 3);
  for (const char* r : {"a", "b", "c", "d"}) s.append(r);
  const auto size = fs::file_size(dir.file());
  s.sync();
  CHECK_EQ(fs::file_size(dir.file()), size);
  CHECK_EQ(restart(dir.file(), 3), "b,c,d");
  s.pop_front();
  s.sync();
  CHECK_EQ(restart(dir.file(), 3), "c,d");
}

TEST_CASE("power cut at every byte: complete records survive and appending works") {
  TempDir dir;
  { Spool s(dir.file(), 10); s.append("aaa"); s.append("bb"); s.append("cccc"); }
  const std::string full = read_all(dir.file());
  CHECK_EQ(full.size(), 33u);
  for (std::size_t cut = 0; cut <= full.size(); ++cut) {
    write_all(dir.file(), full.substr(0, cut));
    std::string expected = cut == 33 ? "aaa,bb,cccc," : cut >= 21 ? "aaa,bb," : cut >= 11 ? "aaa," : "";
    { Spool s(dir.file(), 10); s.append("new"); }
    CHECK_EQ(restart(dir.file()), expected + "new");
  }
}

TEST_CASE("a tail of zeros is not data") {
  TempDir dir;
  { Spool s(dir.file(), 10); s.append("aaa"); }
  write_all(dir.file(), read_all(dir.file()) + std::string(4096, '\0'));
  { Spool s(dir.file(), 10); CHECK_EQ(s.size(), 1u); s.append("b"); }
  CHECK_EQ(restart(dir.file()), "aaa,b");
}

TEST_CASE("a damaged record is skipped; a damaged length ends the file") {
  TempDir dir;
  { Spool s(dir.file(), 10); s.append("aaa"); s.append("bbb"); s.append("ccc"); }
  const std::string good = read_all(dir.file());
  auto damaged = [&](std::size_t at) { std::string d = good; d[at] ^= 0x40; write_all(dir.file(), d); return restart(dir.file()); };
  CHECK_EQ(damaged(11 + 8), "aaa,ccc");   // contents of bbb
  CHECK_EQ(damaged(11 + 5), "aaa,ccc");   // CRC of bbb
  CHECK_EQ(damaged(11 + 0), "aaa");       // length of bbb: now gigantic
  for (std::size_t at = 0; at < good.size(); ++at) {
    damaged(at);
    Spool s(dir.file(), 10);
    s.append("new");
    CHECK(restart(dir.file()).ends_with("new"));
  }
}

TEST_CASE("a leftover temporary file does no harm") {
  TempDir dir;
  { Spool s(dir.file(), 10); s.append("a"); s.append("b"); }
  write_all(dir.file() + ".tmp", "half a compaction, longer than the real thing");
  Spool s(dir.file(), 10);
  CHECK_EQ(s.size(), 2u);
  s.pop_front();
  s.sync();
  CHECK_EQ(restart(dir.file()), "b");
}

TEST_CASE("a write that fails halfway leaves no trace") {
  TempDir dir;
  Spool s(dir.file(), 10);
  s.append("first");  // 13 bytes
  ::signal(SIGXFSZ, SIG_IGN);
  rlimit old{};
  ::getrlimit(RLIMIT_FSIZE, &old);
  const rlimit small{20, old.rlim_max};  // room for 7 more bytes: a "full card"
  ::setrlimit(RLIMIT_FSIZE, &small);
  bool threw = false;
  try { s.append("second"); } catch (const std::system_error&) { threw = true; }
  ::setrlimit(RLIMIT_FSIZE, &old);
  CHECK(threw);
  CHECK_EQ(s.size(), 1u);
  CHECK_EQ(fs::file_size(dir.file()), 13u);
  s.append("third");
  CHECK_EQ(restart(dir.file()), "first,third");
}

TEST_CASE("limits on a record, and a path that cannot work") {
  TempDir dir;
  Spool s(dir.file(), 10);
  CHECK_THROWS(s.append(""), std::invalid_argument);
  CHECK_THROWS(s.append(std::string(65537, 'x')), std::invalid_argument);
  s.append(std::string(65536, 'x'));
  CHECK_EQ(restart(dir.file()).size(), 65536u);
  CHECK_THROWS(Spool("/no/such/dir/spool", 5), std::system_error);
}

TEST_CASE("a path without a directory means the current one") {
  TempDir dir;
  const auto before = fs::current_path();
  fs::current_path(dir.path);
  { Spool s("here.dat", 5); s.append("a"); s.append("b"); s.pop_front(); s.sync(); }
  const std::string found = restart("here.dat");
  fs::current_path(before);
  CHECK_EQ(found, "b");
}

TEST_MAIN()
