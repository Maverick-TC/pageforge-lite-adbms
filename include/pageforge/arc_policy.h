// ARC: Adaptive Replacement Cache (Megiddo & Modha, FAST 2003).
//
// c = number of frames. T1 (seen once recently) and T2 (seen at least twice)
// hold resident pages; B1 and B2 hold only the IDs of pages recently evicted
// from T1 and T2 ("ghosts"). p in [0, c] is the adaptive target size of T1,
// kept as a double.
//
// How the four cases of the paper map onto the pool's calls:
//   hit            -> RecordAccess(x)          (Case I: x to MRU of T2)
//   miss           -> BeforeLoad(x)            (adapt p for Case II/III; trim a
//                                               ghost list for Case IV)
//                     Evict() / Remove(victim)  (REPLACE, or Case IV.A drop of
//                                               LRU T1; only if the pool is full)
//                     RecordAccess(x)           (x to MRU of T2 if it was a ghost,
//                                               else MRU of T1)
// A page leaving T1/T2 is one real eviction (Remove moves it to B1/B2, or drops
// it in Case IV.A when |T1| = c). Trimming a ghost is never an eviction.
#pragma once

#include <cstddef>
#include <list>
#include <unordered_map>
#include <vector>

#include "pageforge/replacement_policy.h"

namespace pageforge {

class ArcPolicy final : public ReplacementPolicy {
 public:
  enum class ListId { kT1, kT2, kB1, kB2 };

  explicit ArcPolicy(std::size_t capacity);

  void BeforeLoad(PageId page) override;
  void RecordAccess(PageId page) override;
  PageId Evict() override;
  void Remove(PageId page) override;
  std::size_t Size() const override { return t1_.size() + t2_.size(); }
  std::string Name() const override { return "arc"; }

  // Inspection helpers (tests, worksheet). Lists are returned LRU -> MRU.
  double P() const { return p_; }
  std::size_t Capacity() const { return c_; }
  std::vector<PageId> List(ListId id) const;
  std::size_t ListSize(ListId id) const { return ListRef(id).size(); }
  // Checks the ARC invariants; returns an empty string if they all hold.
  std::string CheckInvariants() const;

 private:
  struct Entry {
    ListId list;
    std::list<PageId>::iterator pos;
  };
  enum class Plan { kNone, kReplace, kDropT1Lru };

  std::list<PageId>& ListRef(ListId id);
  const std::list<PageId>& ListRef(ListId id) const;
  void PushMru(ListId id, PageId page);
  void Erase(PageId page);
  bool In(PageId page, ListId id) const;

  std::size_t c_;
  double p_ = 0.0;
  std::list<PageId> t1_, t2_, b1_, b2_;  // front = LRU, back = MRU
  std::unordered_map<PageId, Entry> index_;

  // State of the miss currently being handled (set in BeforeLoad).
  PageId incoming_ = 0;
  bool has_incoming_ = false;
  Plan plan_ = Plan::kNone;
  PageId pending_victim_ = 0;
  ListId pending_target_ = ListId::kB1;
  bool pending_drop_ = false;
  bool has_pending_ = false;
};

}  // namespace pageforge
