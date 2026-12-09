// LRU: evict the least recently used resident page. Every hit and every load
// makes the page the most recent one.
#pragma once

#include <list>
#include <unordered_map>

#include "pageforge/replacement_policy.h"

namespace pageforge {

class LruPolicy final : public ReplacementPolicy {
 public:
  void RecordAccess(PageId page) override;
  PageId Evict() override;
  void Remove(PageId page) override;
  std::size_t Size() const override { return order_.size(); }
  std::string Name() const override { return "lru"; }

 private:
  std::list<PageId> order_;  // front = least recent, back = most recent
  std::unordered_map<PageId, std::list<PageId>::iterator> where_;
};

}  // namespace pageforge
