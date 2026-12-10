// Clock (second chance): N frame slots in a ring, one reference bit each.
//
// * A hit sets the page's bit to 1; the hand does not move.
// * While the pool is filling, pages take free slots in order 0, 1, 2, ...
// * Evict(): starting at the hand, a slot with bit 1 is cleared and skipped;
//   the first slot with bit 0 is the victim. The incoming page then takes that
//   exact slot (bit 1) and the hand moves one step past it.
#pragma once

#include <cstddef>
#include <unordered_map>
#include <vector>

#include "pageforge/replacement_policy.h"

namespace pageforge {

class ClockPolicy final : public ReplacementPolicy {
 public:
  explicit ClockPolicy(std::size_t frames);

  void RecordAccess(PageId page) override;
  PageId Evict() override;
  void Remove(PageId page) override;
  std::size_t Size() const override { return slot_of_.size(); }
  std::string Name() const override { return "clock"; }

  // Inspection helpers for tests.
  std::size_t Hand() const { return hand_; }
  bool SlotUsed(std::size_t slot) const { return slots_.at(slot).used; }
  PageId SlotPage(std::size_t slot) const { return slots_.at(slot).page; }
  bool SlotBit(std::size_t slot) const { return slots_.at(slot).ref; }

 private:
  struct Slot {
    PageId page = 0;
    bool used = false;
    bool ref = false;
  };
  static constexpr std::size_t kNoSlot = static_cast<std::size_t>(-1);

  std::vector<Slot> slots_;
  std::unordered_map<PageId, std::size_t> slot_of_;
  std::size_t hand_ = 0;
  std::size_t next_free_ = 0;          // next never-used slot while filling
  std::size_t reuse_slot_ = kNoSlot;   // slot freed by the last Evict()/Remove()
};

}  // namespace pageforge
