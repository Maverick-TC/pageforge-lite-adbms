#include "pageforge/clock_policy.h"

#include <stdexcept>

namespace pageforge {

ClockPolicy::ClockPolicy(std::size_t frames) : slots_(frames) {
  if (frames == 0) throw std::invalid_argument("Clock needs at least one frame");
}

void ClockPolicy::RecordAccess(PageId page) {
  auto it = slot_of_.find(page);
  if (it != slot_of_.end()) {
    slots_[it->second].ref = true;  // hit: set bit, hand stays
    return;
  }

  // Load: take the slot freed by the last eviction, else the next free slot
  // in fill order 0, 1, 2, ...
  std::size_t slot = kNoSlot;
  if (reuse_slot_ != kNoSlot) {
    slot = reuse_slot_;
    reuse_slot_ = kNoSlot;
    hand_ = (slot + 1) % slots_.size();  // hand moves one step past the new page
  } else {
    while (next_free_ < slots_.size() && slots_[next_free_].used) ++next_free_;
    if (next_free_ >= slots_.size()) throw std::logic_error("Clock: no free slot for load");
    slot = next_free_++;
  }
  slots_[slot] = Slot{page, true, true};
  slot_of_.emplace(page, slot);
}

PageId ClockPolicy::Evict() {
  if (slot_of_.empty()) throw std::logic_error("Clock: Evict() on empty policy");
  // At most two sweeps: the first clears every set bit it passes.
  for (std::size_t steps = 0; steps <= 2 * slots_.size(); ++steps) {
    Slot& s = slots_[hand_];
    if (s.used) {
      if (!s.ref) return s.page;  // victim found; the hand stays on its slot
      s.ref = false;
    }
    hand_ = (hand_ + 1) % slots_.size();
  }
  throw std::logic_error("Clock: no victim found");
}

void ClockPolicy::Remove(PageId page) {
  auto it = slot_of_.find(page);
  if (it == slot_of_.end()) return;
  const std::size_t slot = it->second;
  slots_[slot] = Slot{};
  slot_of_.erase(it);
  reuse_slot_ = slot;  // the incoming page takes exactly this slot
}

}  // namespace pageforge
