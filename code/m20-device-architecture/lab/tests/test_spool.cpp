// Tests for nk/spool.hpp (TODO 5 to 9).
#include "nk/spool.hpp"

#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/wait.h>

#include <chrono>
#include <csignal>
#include <filesystem>
#include <thread>

#include "helpers.hpp"

using nk::Spool;
namespace fs = std::filesystem;

// A test cannot pull the plug, but it can watch what the headers ask the kernel for. These two
// functions stand in front of the real ones: they write down the call, then pass it on.
static std::string calls;

extern "C" int fsync(int fd) {
  struct stat info{};
  ::fstat(fd, &info);
  calls += S_ISDIR(info.st_mode) ? "fsync-directory " : "fsync-file ";
  return static_cast<int>(::syscall(SYS_fsync, fd));
}
extern "C" int rename(const char* from, const char* to) noexcept {
  calls += "rename ";
  return static_cast<int>(::syscall(SYS_renameat2, AT_FDCWD, from, AT_FDCWD, to, 0));
}

namespace {

// The bytes of one record on the card, made without your code: [length][crc][bytes].
std::string on_card(const std::string& text) {
  nk::ByteWriter out;
  out.u32(static_cast<std::uint32_t>(text.size())).u32(nk::crc32(nk::as_bytes(text))).text(text);
  return nk::to_text(out.view());
}

// The records in a file, as "a,b,c", read without your code. It must have no torn end.
std::string records_in(const std::string& path) {
  const std::string data = read_file(path);
  nk::ByteReader in(nk::as_bytes(data));
  std::string all;
  while (in.remaining() > 0) {
    const std::uint32_t length = in.u32(), crc = in.u32();
    const nk::ByteView bytes = in.bytes(length);
    if (length == 0 || nk::crc32(bytes) != crc) return all + "(damaged)";
    all += (all.empty() ? "" : ",") + nk::to_text(bytes);
  }
  return all;
}

// What a new start of the program would find. Works on a copy, so it changes nothing.
std::string after_restart(const std::string& path, std::size_t max = 100) {
  const std::string copy = path + ".copy";
  fs::copy_file(path, copy, fs::copy_options::overwrite_existing);
  std::string all;
  for (Spool spool(copy, max); spool.size() > 0; spool.pop_front()) {
    all += (all.empty() ? "" : ",") + spool.front().value_or("?");
  }
  return all;
}

void same(const std::string& what, const std::string& got, const std::string& expected) {
  require(got == expected, what + "\n        got:      " + got + "\n        expected: " + expected);
}

ino_t inode(const std::string& path) {
  struct stat info{};
  if (::stat(path.c_str(), &info) < 0) nk::throw_errno("stat " + path);
  return info.st_ino;
}

}  // namespace

TEST_CASE("TODO 5: a restart finds the records again, in order") {
  const nktest::TempDir dir;
  const std::string binary("t\0w\no", 5);
  write_file(dir.file("s"), on_card("one") + on_card(binary) + on_card("three"));
  Spool spool(dir.file("s"), 10);
  CHECK_EQ(spool.size(), 3u);
  same("the oldest", spool.front().value_or("(nothing)"), "one");
}

TEST_CASE("TODO 5: a file with more than max_records keeps the newest") {
  const nktest::TempDir dir;
  write_file(dir.file("s"), on_card("a") + on_card("b") + on_card("c") + on_card("d"));
  const Spool spool(dir.file("s"), 2);
  CHECK_EQ(spool.size(), 2u);
  same("front()", spool.front().value_or("(nothing)"), "c");
  CHECK_EQ(spool.dropped(), 0u);
}

TEST_CASE("TODO 6: append writes [length][crc][bytes] and front() is the oldest") {
  const nktest::TempDir dir;
  Spool spool(dir.file("s"), 10);
  spool.append("123456789");
  require(read_file(dir.file("s")) == std::string("\0\0\0\x09\xCB\xF4\x39\x26" "123456789", 17),
          "the file must be: length 00 00 00 09, crc cb f4 39 26, then the nine bytes");
  spool.append("second");
  CHECK_EQ(spool.size(), 2u);
  same("front()", spool.front().value_or("(nothing)"), "123456789");
}

TEST_CASE("TODO 6: empty and oversized records are refused, and nothing is written") {
  const nktest::TempDir dir;
  Spool spool(dir.file("s"), 10);
  CHECK_THROWS(spool.append(""), std::invalid_argument);
  CHECK_THROWS(spool.append(std::string(65537, 'x')), std::invalid_argument);
  CHECK_EQ(fs::file_size(dir.file("s")), 0u);
  spool.append(std::string(65536, 'x'));
  CHECK_EQ(spool.size(), 1u);
}

TEST_CASE("TODO 6: a full spool drops the oldest record and counts it") {
  const nktest::TempDir dir;
  Spool spool(dir.file("s"), 3);
  for (const char* r : {"a", "b", "c"}) spool.append(r);
  CHECK_EQ(spool.dropped(), 0u);
  spool.append("d");
  CHECK_EQ(spool.size(), 3u);
  CHECK_EQ(spool.dropped(), 1u);
  same("front() after a drop", spool.front().value_or("(nothing)"), "b");
}

TEST_CASE("TODO 6: a write that fails halfway leaves no trace (needs file_size_ from TODO 5)") {
  const nktest::TempDir dir;
  write_file(dir.file("s"), on_card("first"));   // 13 bytes, from an earlier run
  Spool spool(dir.file("s"), 10);
  ::signal(SIGXFSZ, SIG_IGN);
  rlimit old{};
  ::getrlimit(RLIMIT_FSIZE, &old);
  const rlimit small{20, old.rlim_max};   // room for 7 more bytes: a "full card"
  ::setrlimit(RLIMIT_FSIZE, &small);
  bool threw = false;
  try { spool.append("second"); } catch (const std::system_error&) { threw = true; }
  ::setrlimit(RLIMIT_FSIZE, &old);
  require(threw, "the card was full, so append() must throw");
  CHECK_EQ(spool.size(), 1u);
  spool.append("third");
  same("the file after a failed and a good append()", records_in(dir.file("s")), "first,third");
}

TEST_CASE("TODO 7: pop_front removes the oldest, and an emptied spool empties its file") {
  const nktest::TempDir dir;
  Spool spool(dir.file("s"), 10);
  spool.pop_front();   // nothing there: harmless
  spool.append("a");
  spool.append("b");
  spool.pop_front();
  same("front() after one pop", spool.front().value_or("(nothing)"), "b");
  require(fs::file_size(dir.file("s")) == 18, "pop_front() must not touch the file while records are waiting");
  spool.pop_front();
  CHECK(!spool.front());
  require(fs::file_size(dir.file("s")) == 0, "the last record is gone, so the file must be cut to 0 bytes");
  spool.append("c");
  same("the file after a new append()", records_in(dir.file("s")), "c");
}

TEST_CASE("TODO 8: a power cut at any byte loses only the torn record") {
  const nktest::TempDir dir;
  const std::string path = dir.file("s");
  const std::string full = on_card("aaa") + on_card("bb") + on_card("cccc");   // ends at 11, 21, 33
  for (std::size_t cut = 0; cut <= full.size(); ++cut) {
    write_file(path, full.substr(0, cut));
    { Spool spool(path, 10); spool.append("new"); }
    const std::string kept = cut == 33 ? "aaa,bb,cccc," : cut >= 21 ? "aaa,bb," : cut >= 11 ? "aaa," : "";
    same("file cut after byte " + std::to_string(cut) + ", then append(\"new\"), then a restart",
         after_restart(path), kept + "new");
  }
}

TEST_CASE("TODO 8: a flipped bit costs one record, zeros at the end cost none") {
  const nktest::TempDir dir;
  std::string data = on_card("aaa") + on_card("bb") + on_card("cccc");
  data[19] ^= 1;   // the first b
  write_file(dir.file("s"), data);
  { const Spool spool(dir.file("s"), 10); }
  same("one bit of \"bb\" flipped", records_in(dir.file("s")), "aaa,cccc");
  write_file(dir.file("s"), on_card("aaa") + std::string(100, '\0'));
  { const Spool spool(dir.file("s"), 10); }
  same("100 zero bytes behind the last record", records_in(dir.file("s")), "aaa");
}

TEST_CASE("TODO 8: compaction makes a new file, and a leftover .tmp does no harm") {
  const nktest::TempDir dir;
  const std::string path = dir.file("s");
  write_file(path, on_card("aaa") + "torn");
  write_file(path + ".tmp", std::string(500, 'x'));   // from a crash in the middle of a compaction
  const ino_t before = inode(path);
  Spool spool(path, 10);
  require(inode(path) != before, "the damaged file was edited in place. Write a new one and rename it");
  require(!fs::exists(path + ".tmp"), "the .tmp file is still there: rename() it over the spool file");
  spool.append("next");
  same("append() after the compaction must go to the new file", records_in(path), "aaa,next");
}

TEST_CASE("TODO 8: the four steps happen, in the right order") {
  const nktest::TempDir dir;
  write_file(dir.file("s"), on_card("aaa") + "torn");
  calls.clear();
  const Spool spool(dir.file("s"), 10);
  // The very first one comes from the constructor: the name of a new file must be safe, too.
  same("calls while a damaged file is opened", calls, "fsync-directory fsync-file rename fsync-directory ");
}

TEST_CASE("TODO 8: the file never holds more than 2 * max_records") {
  const nktest::TempDir dir;
  Spool spool(dir.file("s"), 3);
  std::uintmax_t largest = 0;
  for (int i = 10; i < 99; ++i) {
    spool.append(std::to_string(i));
    largest = std::max(largest, fs::file_size(dir.file("s")));
  }
  CHECK_EQ(largest, 60u);   // 6 records of 10 bytes
  CHECK_EQ(spool.dropped(), 86u);
  same("the newest three", after_restart(dir.file("s"), 3), "96,97,98");
}

TEST_CASE("TODO 9: popped records come back without sync(), and stay away after it") {
  const nktest::TempDir dir;
  const std::string path = dir.file("s");
  Spool spool(path, 10);
  for (const char* r : {"a", "b", "c", "d"}) spool.append(r);
  spool.pop_front();
  same("restart before sync()", after_restart(path), "a,b,c,d");
  spool.sync();
  same("restart after sync()", after_restart(path), "b,c,d");
  spool.append("e");
  spool.sync();
  same("one more append() and sync()", after_restart(path), "b,c,d,e");
}

TEST_CASE("TODO 9: sync() rewrites the file only if popped records would come back") {
  const nktest::TempDir dir;
  const std::string path = dir.file("s");
  Spool spool(path, 3);
  for (const char* r : {"a", "b", "c", "d"}) spool.append(r);   // a is dropped, not popped
  const ino_t before = inode(path);
  calls.clear();
  spool.sync();
  same("calls made by sync()", calls, "fsync-file ");
  require(inode(path) == before, "nothing was popped, and a restart would load b,c,d anyway. fsync() is enough");
  same("restart", after_restart(path, 3), "b,c,d");
  spool.pop_front();
  spool.sync();
  same("restart after a pop and sync()", after_restart(path, 3), "c,d");
}

TEST_CASE("everything: a writer is killed again and again, and no synced record is lost") {
  const nktest::TempDir dir;
  const std::string path = dir.file("s"), promised = dir.file("promised");
  int next = 1;
  for (int round = 0; round < 15; ++round) {
    const pid_t child = ::fork();   // a second process that runs the same program from here on
    if (child < 0) nk::throw_errno("fork");
    if (child == 0) {
      try {
        Spool spool(path, 100'000);
        const nk::UniqueFd note(::open(promised.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644));
        for (int i = next;; ++i) {
          spool.append(std::to_string(i));
          spool.sync();
          const std::string text = std::to_string(i) + " ";   // "i is safe now"
          if (::pwrite(note.get(), text.data(), text.size(), 0) < 0) ::_exit(1);
        }
      } catch (...) {
      }
      ::_exit(1);
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(20 + 7 * round));
    ::kill(child, SIGKILL);
    int status = 0;
    ::waitpid(child, &status, 0);
    require(WIFSIGNALED(status), "the writer stopped by itself: did append() or sync() throw?");

    const std::string note = read_file(promised);
    const int safe = note.empty() ? next - 1 : std::stoi(note);
    const std::string copy = path + ".copy";
    fs::copy_file(path, copy, fs::copy_options::overwrite_existing);
    { const Spool repaired(copy, 100'000); }   // a restart: cuts off a torn end
    const std::string data = read_file(copy);
    nk::ByteReader in(nk::as_bytes(data));
    int last = 0;
    while (in.remaining() > 0) {
      const std::uint32_t length = in.u32();
      in.u32();
      const int number = std::stoi(nk::to_text(in.bytes(length)));
      require(number == last + 1, "after a kill, record " + std::to_string(last + 1) + " is missing");
      last = number;
    }
    require(last >= safe, "record " + std::to_string(safe) + " was synced, but after the kill the last one is " +
                              std::to_string(last));
    next = last + 1;
  }
}

TEST_MAIN()
