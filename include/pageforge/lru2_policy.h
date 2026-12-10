// LRU-2 (LRU-K with K = 2).
//
// Each resident page keeps its last two access times. Time is the 0-based
// index of the access in the stream (it advances on every RecordAccess call,
// i.e. on every hit and every load). Victim choice:
//   1. pages with fewer than two accesses go first, earliest first access first;
//   2. otherwise the page whose second-most-recent access is oldest.
// History is deleted on eviction, so a reloaded page starts fresh.
#pragma once

#include <cstdint>
#include <set>
#include <unordered_map>
#include <utility>

#include "pageforge/replacement_policy.h"

namespace pageforge {

class Lru2Policy final : public ReplacementPolicy {
 public:
  void RecordAccess(PageId page) override;
  PageId Evict() override;
  void Remove(PageId page) override;
  std::size_t Size() const override { return history_.size(); }
  std::string Name() const override { return "lru2"; }

  // Number of accesses performed so far (the next access time).
  std::uint64_t Now() const { return now_; }

 private:
  struct History {
    std::uint64_t last = 0;    // most recent access time
    std::uint64_t prev = 0;    // second most recent (valid if count >= 2)
    std::uint32_t count = 0;   // 1 or 2 (saturates)
  };
  // Ordering key: (class, time). Class 0 = fewer than two accesses (key time =
  // the single access); class 1 = two accesses (key time = second most recent).
  using Key = std::pair<int, std::uint64_t>;
  static Key KeyOf(const History& h) {
    return h.count < 2 ? Key{0, h.last} : Key{1, h.prev};
  }

  std::unordered_map<PageId, History> history_;
  std::set<std::pair<Key, PageId>> order_;  // begin() = next victim
  std::uint64_t now_ = 0;
};

}  // namespace pageforge
