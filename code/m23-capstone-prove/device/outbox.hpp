// Every reading that the broker has not confirmed yet. New ones wait in memory, and move to the SD
// card (the Spool) while there is an outage. The order never changes: the card is always older.
//
//   add() --> [ card: oldest ... ] [ memory: ... newest ]
//               ^ next(), sent(), acknowledged() work at this end
//
// No network and no clock in here, so the tests can play an outage in a few microseconds.
#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <utility>

#include "nk/spool.hpp"

class Outbox {
 public:
  Outbox(const std::string& path, std::size_t max_records)
      : card_(path, max_records), max_records_(max_records) {}

  void add(std::string record) {
    memory_.push_back(std::move(record));
    // Only happens if the card has been refusing our data for a long time.
    if (memory_.size() > max_records_) {
      memory_.pop_front();
      ++dropped_;
      if (card_.size() == 0) in_flight_.reset();   // the one we dropped may be the one on its way
    }
  }

  // The reading to send now: the oldest one. nullopt while another one is on its way, because a
  // reading leaves the outbox only when it is confirmed, and one at a time keeps that simple.
  std::optional<std::string> next() const {
    if (in_flight_) return std::nullopt;
    if (card_.size() > 0) return card_.front();
    if (!memory_.empty()) return memory_.front();
    return std::nullopt;
  }

  // The reading from next() has gone out under this packet id.
  void sent(std::uint16_t id) { in_flight_ = id; }

  // The broker has confirmed a packet. Was it our reading? Then forget the reading, now and not
  // earlier. Packets that carry something else, such as our status, get confirmed as well.
  bool acknowledged(std::uint16_t id) {
    if (in_flight_ != id) return false;
    in_flight_.reset();
    if (card_.size() > 0) {
      card_.pop_front();
      card_changed_ = true;
    } else {
      memory_.pop_front();
    }
    return true;
  }

  // Whatever was on its way may have arrived or not. Nobody will tell us, so send it again.
  void connection_lost() { in_flight_.reset(); }

  // Brings the card up to date and returns how many readings moved to it. While the broker answers
  // and nothing is waiting on the card, there is nothing to do, and the card is left alone. If
  // this throws (a full card, for example), no reading is lost: they are still in memory.
  std::size_t save(bool online) {
    std::size_t moved = 0;
    if (!online || card_.size() > 0) {
      for (; !memory_.empty(); ++moved) {
        const std::size_t dropped_before = card_.dropped();
        card_.append(memory_.front());
        memory_.pop_front();
        card_changed_ = true;
        // The card was full and gave up its oldest reading: the one that is on its way. What is at
        // the front now has not been sent, so the coming acknowledgement must not remove it.
        if (card_.dropped() != dropped_before) in_flight_.reset();
      }
    }
    if (card_changed_) card_.sync();
    card_changed_ = false;
    return moved;
  }

  std::size_t size() const { return card_.size() + memory_.size(); }
  std::size_t on_card() const { return card_.size(); }
  std::size_t dropped() const { return card_.dropped() + dropped_; }

 private:
  nk::Spool card_;
  std::deque<std::string> memory_;
  std::size_t max_records_;
  std::optional<std::uint16_t> in_flight_;   // the packet id of the oldest reading, if it is out
  bool card_changed_ = false;                // since the last sync()
  std::size_t dropped_ = 0;
};
