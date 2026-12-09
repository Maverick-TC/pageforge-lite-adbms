// The simulated buffer pool shared by `sim` and `index_sim`.
//
// It holds page IDs only (no page contents). It counts hits, misses,
// evictions and dirty write-backs, and asks its ReplacementPolicy for victims.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <unordered_map>

#include "pageforge/replacement_policy.h"
#include "pageforge/types.h"

namespace pageforge {

struct BufferStats {
  std::uint64_t hits = 0;
  std::uint64_t misses = 0;
  std::uint64_t evictions = 0;
  std::uint64_t writebacks = 0;

  std::uint64_t Accesses() const { return hits + misses; }
  // hits / (hits + misses); 0.0 when there were no accesses.
  double HitRatio() const;
};

class BufferPool {
 public:
  // Throws std::invalid_argument if frames == 0 or policy is null.
  BufferPool(std::size_t frames, std::unique_ptr<ReplacementPolicy> policy);

  // Simulates one page access. Returns true on a hit.
  bool Access(PageId page, AccessType type);

  const BufferStats& Stats() const { return stats_; }
  std::size_t Capacity() const { return capacity_; }
  std::size_t ResidentCount() const { return frames_.size(); }
  bool IsResident(PageId page) const { return frames_.count(page) != 0; }
  bool IsDirty(PageId page) const;
  const ReplacementPolicy& Policy() const { return *policy_; }

 private:
  struct Frame {
    bool dirty = false;
  };

  std::size_t capacity_;
  std::unique_ptr<ReplacementPolicy> policy_;
  std::unordered_map<PageId, Frame> frames_;  // resident pages
  BufferStats stats_;
};

}  // namespace pageforge
