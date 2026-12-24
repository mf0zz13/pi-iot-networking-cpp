// M20 — Store and forward: keep readings in a file while the network is down, and lose none of them when
// the power fails too.
//
// The file is a row of records, each [u32 length][u32 crc32][bytes], big-endian. New records are
// only ever added at the end, so a power cut can damage nothing but the last one, and the CRC
// tells us when it did. Removing a record from the front of a file is impossible without rewriting
// it, so pop_front() only remembers that the record is finished; now and then the unfinished ones
// are copied to a fresh file (compaction). That keeps writes, and SD-card wear, low.
//
// The promise: after sync(), a power cut loses nothing that was appended and brings back nothing
// that was popped. Changes since the last sync() may be lost or undone, so a record can be sent
// twice. Receivers must accept that (it is what MQTT QoS 1 means by "at least once").
#pragma once
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <deque>
#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

#include "nk/bytes.hpp"
#include "nk/error.hpp"
#include "nk/unique_fd.hpp"

namespace nk {

// The CRC-32 of Ethernet, zip and PNG. It catches accidents, not attackers.
inline std::uint32_t crc32(ByteView data) {
  std::uint32_t crc = 0xFFFFFFFF;
  for (const std::uint8_t byte : data) {
    crc ^= byte;
    for (int bit = 0; bit < 8; ++bit) crc = (crc & 1) ? (crc >> 1) ^ 0xEDB88320 : crc >> 1;
  }
  return ~crc;
}

// A new or renamed file is only safe once its DIRECTORY has reached the disk as well: the file's
// name is stored there, not in the file.
inline void fsync_directory(const std::string& directory) {
  const UniqueFd fd(::open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC));
  if (!fd) throw_errno("open directory " + directory);
  if (::fsync(fd.get()) < 0) throw_errno("fsync directory " + directory);
}

class Spool {
 public:
  // Opens or creates the file and reads back what an earlier run left behind. Records that fail
  // their CRC are skipped. Use one Spool per file.
  Spool(std::string path, std::size_t max_records) : path_(std::move(path)), max_records_(max_records) {
    if (max_records == 0) throw std::invalid_argument("Spool: max_records must be at least 1");
    fd_ = open_file(path_, 0);
    fsync_directory(directory());
    const bool damaged = load();
    if (damaged) compact();  // otherwise new records would land behind the damage and be unreadable
  }

  // Adds a record at the end. If the spool is full, the oldest record is dropped: during a long
  // outage, recent readings are worth more than old ones. If this throws, nothing was added.
  void append(std::string_view record) {
    // TODO 6: a) An empty record, or one with more than kMaxRecordSize bytes: throw
    //            std::invalid_argument and change nothing.
    //         b) If records_in_file_ - records_.size() has reached max_records_, call compact().
    //            So many records in the file are finished that a new file is worth its price.
    //         c) write_to_file(encode(record)). Both are given. If it throws, let it throw.
    //         d) Only now count the record in records_in_file_ and add it to records_.
    //         e) More than max_records_ waiting? Remove the oldest from records_ (not from the
    //            file) and count it in dropped_.
    (void)record;
    throw std::logic_error("TODO 6: Spool::append");
  }

  // The oldest record, or nullopt if there is none. Send it, wait until the other side has
  // confirmed it, and only then pop it.
  std::optional<std::string> front() const {
    if (records_.empty()) return std::nullopt;
    return records_.front();
  }

  // Does nothing if the spool is empty.
  void pop_front() {
    // TODO 7: a) Remove the oldest record from records_, if there is one. Leave the file alone.
    //         b) If that was the last one, cut the file to 0 bytes with ::ftruncate(fd_.get(), 0)
    //            and set records_in_file_ and file_size_ to 0. Check the call for an error.
    throw std::logic_error("TODO 7: Spool::pop_front");
  }

  std::size_t size() const { return records_.size(); }

  // How many records were lost because the spool was full, since this object was created.
  std::size_t dropped() const { return dropped_; }

  // Forces everything onto the SD card and keeps the promise at the top. write() alone only
  // reaches the kernel's memory. fsync() is slow and wears the card: call this every minute or so
  // and before shutting down, not after every record.
  void sync() {
    // TODO 9: a) If we restarted now, load() would find min(records_in_file_, max_records_)
    //            records. If that is more than records_ holds, popped records would come back:
    //            write a new file with compact().
    //         b) Otherwise fsync() the file, and check the call for an error.
    throw std::logic_error("TODO 9: Spool::sync");
  }

 private:
  static constexpr std::size_t kMaxRecordSize = 65536;
  static constexpr std::size_t kHeaderSize = 8;

  static UniqueFd open_file(const std::string& path, int extra_flags) {
    UniqueFd fd(::open(path.c_str(), O_RDWR | O_CREAT | O_APPEND | O_CLOEXEC | extra_flags, 0644));
    if (!fd) throw_errno("open " + path);
    return fd;
  }

  static Bytes encode(std::string_view record) {
    ByteWriter out;
    out.u32(static_cast<std::uint32_t>(record.size())).u32(crc32(as_bytes(record))).text(record);
    return out.take();
  }

  static void write_all(int fd, ByteView data, const std::string& path) {
    while (!data.empty()) {
      const ssize_t n = ::write(fd, data.data(), data.size());
      if (n < 0 && errno == EINTR) continue;
      if (n < 0) throw_errno("write " + path);
      data = data.subspan(static_cast<std::size_t>(n));
    }
  }

  std::string directory() const {
    const auto parent = std::filesystem::path(path_).parent_path();
    return parent.empty() ? "." : parent.string();
  }

  Bytes read_file() const {
    Bytes data;
    std::uint8_t buffer[4096];
    while (true) {
      const ssize_t n = ::read(fd_.get(), buffer, sizeof buffer);
      if (n < 0 && errno == EINTR) continue;
      if (n < 0) throw_errno("read " + path_);
      if (n == 0) return data;
      data.insert(data.end(), buffer, buffer + n);
    }
  }

  // Returns true if any part of the file was unreadable.
  bool load() {
    const Bytes data = read_file();
    // TODO 5: Read [u32 length][u32 crc][bytes] with a ByteReader until nothing is left.
    //         - Fewer than kHeaderSize bytes left: torn. Return true.
    //         - A length of 0, above kMaxRecordSize, or more than there is: return true. Nobody can
    //           know where the next record begins.
    //         - The length is fine but crc32() differs: skip this record, remember that the file is
    //           damaged, and go on with the next one.
    //         - A good record: add it to records_, and count it in records_in_file_. If there are
    //           more than max_records_ now, remove the oldest from records_. It is not "dropped".
    //         At the end set file_size_ to the size of the data. Return whether there was damage.
    (void)data;
    throw std::logic_error("TODO 5: Spool::load");
  }

  void write_to_file(const Bytes& data) {
    try {
      write_all(fd_.get(), data, path_);
    } catch (...) {
      // The card may be full with half a record written. Cut that half off again, or every later
      // record would end up behind it and be lost at the next start.
      if (::ftruncate(fd_.get(), static_cast<off_t>(file_size_)) < 0)
        std::perror("spool: could not remove a partial record");
      throw;
    }
    file_size_ += data.size();
  }

  // Replaces the file by one that holds only the waiting records. The order matters:
  //   1. write a temporary file    2. fsync it    3. rename it over the old one
  //   4. fsync the directory
  // rename() is atomic: at every moment the name refers to the complete old file or the complete
  // new one. Without step 2 the new name could reach the disk before the new contents.
  void compact() {
    const std::string temporary = path_ + ".tmp";
    UniqueFd fresh = open_file(temporary, O_TRUNC);  // may exist from a crash halfway through
    Bytes data;
    for (const auto& record : records_) {
      const Bytes encoded = encode(record);
      data.insert(data.end(), encoded.begin(), encoded.end());
    }
    // TODO 8: The new contents are in `data`. Now the four steps from the comment above, in that
    //         order. write_all(), fsync_directory() and directory() are given; ::fsync and
    //         ::rename are system calls, so check them. After the rename, bring the members up to
    //         date: fd_ becomes `fresh` (std::move), records_in_file_ and file_size_ describe the
    //         new file.
    throw std::logic_error("TODO 8: Spool::compact");
  }

  std::string path_;
  std::size_t max_records_;
  UniqueFd fd_;
  std::deque<std::string> records_;   // the records still waiting, oldest first
  std::size_t records_in_file_ = 0;   // waiting + finished; the finished ones come first
  std::size_t file_size_ = 0;         // in bytes, up to the end of the last complete record
  std::size_t dropped_ = 0;
};

}  // namespace nk
