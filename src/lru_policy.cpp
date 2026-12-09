#include "pageforge/lru_policy.h"

#include <stdexcept>

namespace pageforge {

void LruPolicy::RecordAccess(PageId page) {
  auto it = where_.find(page);
  if (it != where_.end()) {
    // Hit: move to the most-recent end without reallocating the node.
    order_.splice(order_.end(), order_, it->second);
    return;
  }
  order_.push_back(page);
  where_.emplace(page, std::prev(order_.end()));
}

PageId LruPolicy::Evict() {
  if (order_.empty()) throw std::logic_error("LRU: Evict() on empty policy");
  return order_.front();
}

void LruPolicy::Remove(PageId page) {
  auto it = where_.find(page);
  if (it == where_.end()) return;
  order_.erase(it->second);
  where_.erase(it);
}

}  // namespace pageforge
