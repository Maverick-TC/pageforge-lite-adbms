#include "pageforge/lru2_policy.h"

#include <stdexcept>

namespace pageforge {

void Lru2Policy::RecordAccess(PageId page) {
  const std::uint64_t t = now_++;
  auto it = history_.find(page);
  if (it == history_.end()) {
    History h;
    h.last = t;
    h.count = 1;
    history_.emplace(page, h);
    order_.insert({KeyOf(h), page});
    return;
  }
  History& h = it->second;
  order_.erase({KeyOf(h), page});
  h.prev = h.last;
  h.last = t;
  if (h.count < 2) ++h.count;
  order_.insert({KeyOf(h), page});
}

PageId Lru2Policy::Evict() {
  if (order_.empty()) throw std::logic_error("LRU-2: Evict() on empty policy");
  return order_.begin()->second;
}

void Lru2Policy::Remove(PageId page) {
  auto it = history_.find(page);
  if (it == history_.end()) return;
  order_.erase({KeyOf(it->second), page});
  history_.erase(it);  // no history is kept for non-resident pages
}

}  // namespace pageforge
